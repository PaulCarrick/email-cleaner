#include "email_cleaner/background_service.hpp"

#include <sys/select.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <chrono>
#include <cstring>
#include <iostream>
#include <streambuf>

#include "email_cleaner/date_windows.hpp"
#include "email_cleaner/provider_factory.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

namespace {

constexpr auto idleShutdownTime = std::chrono::minutes(30);
constexpr std::size_t maximumRequestSize = 64 * 1024;

// Sends whole lines written to std::cout (such as sign-in instructions) to the running job's log,
// so the app can show them.
class JobLogBuffer : public std::streambuf {
public:
  explicit JobLogBuffer(std::function<void(const std::string&)> sink) : sink(std::move(sink)) {}

protected:
  int overflow(int character) override {
    if (character == traits_type::eof()) {
      return character;
    }
    std::lock_guard lock(mutex);
    if (character == '\n') {
      sink(pending);
      pending.clear();
    } else {
      pending.push_back(static_cast<char>(character));
    }
    return character;
  }

private:
  std::function<void(const std::string&)> sink;
  std::string pending;
  std::mutex mutex;
};

std::string settingsDirectoryOf(const std::filesystem::path& settingsPath) {
  return settingsPath.parent_path().string();
}

}  // namespace

std::filesystem::path BackgroundService::socketPath(const std::filesystem::path& settingsPath) {
  return std::filesystem::path(settingsDirectoryOf(settingsPath)) / "service.sock";
}

BackgroundService::BackgroundService(std::filesystem::path settingsPath) : settingsPath(std::move(settingsPath)) {}

BackgroundService::~BackgroundService() {
  if (job) {
    job->requestPause();
  }
  if (worker.joinable()) {
    worker.join();
  }
}

void BackgroundService::joinFinishedWorker() {
  if (worker.joinable() && job && !job->isBusy()) {
    worker.join();
  }
}

nlohmann::json BackgroundService::startJob(const std::string& modeText, const std::string& period) {
  if (job && job->isBusy()) {
    return {{"ok", false}, {"error", "A run is already in progress."}};
  }
  joinFinishedWorker();
  const Settings settings = loadSettingsFromFile(settingsPath);
  migrateSecretsFromKeychain(settings);
  const BatchMode mode = modeText == "clean" ? BatchMode::Clean : BatchMode::Preview;
  auto providerFactory = [this, settings](std::ostream&) {
    std::map<std::string, std::unique_ptr<MailProvider>> providers;
    for (const auto& account : settings.accounts) {
      providers[account.name] = createMailProvider(httpClient, settings, account);
    }
    return providers;
  };
  job = std::make_shared<BatchJob>(settings, mode, providerFactory, &httpClient);
  job->limitToPeriod(period);
  std::shared_ptr<BatchJob> runningJob = job;
  worker = std::thread([runningJob] { runningJob->run(); });
  return {{"ok", true}};
}

nlohmann::json BackgroundService::handleRequest(const nlohmann::json& request) {
  const std::string command = request.value("command", std::string());
  std::lock_guard lock(jobMutex);
  try {
    if (command == "ping") {
      return {{"ok", true}};
    }
    if (command == "start") {
      return startJob(request.value("mode", std::string("preview")), request.value("period", std::string("all")));
    }
    if (command == "status") {
      return {{"ok", true}, {"status", job ? job->status() : nlohmann::json{{"state", "idle"}}}};
    }
    if (command == "results") {
      if (!job) {
        return {{"ok", true}, {"results", {{"offset", 0}, {"total", 0}, {"entries", nlohmann::json::array()}}}};
      }
      return {{"ok", true},
              {"results", job->results(request.value("offset", std::size_t{0}), request.value("limit", std::size_t{20}))}};
    }
    if (command == "pause") {
      if (job) {
        job->requestPause();
      }
      return {{"ok", true}};
    }
    if (command == "move") {
      if (!job) {
        return {{"ok", false}, {"error", "There is no preview to move."}};
      }
      if (job->isBusy()) {
        job->requestMoveFound();  // Done between windows.
      } else {
        joinFinishedWorker();
        std::shared_ptr<BatchJob> movingJob = job;
        worker = std::thread([movingJob] { movingJob->moveFound(); });
      }
      return {{"ok", true}};
    }
    if (command == "ignore") {
      if (!job) {
        return {{"ok", false}, {"error", "There is no run to change."}};
      }
      const bool changed = job->setIgnored(request.value("index", std::size_t{0}), request.value("ignored", true));
      return changed ? nlohmann::json{{"ok", true}}
                     : nlohmann::json{{"ok", false}, {"error", "This match was already moved and can't be ignored."}};
    }
    if (command == "startOver") {
      if (job && job->isBusy()) {
        return {{"ok", false}, {"error", "Pause the run before starting over."}};
      }
      const Settings settings = loadSettingsFromFile(settingsPath);
      ProcessedRanges(settings.moveLogPath.parent_path() / "processed-ranges.json").clear();
      return {{"ok", true}};
    }
    if (command == "shutdown") {
      shutdownRequested = true;
      if (job) {
        job->requestPause();
      }
      return {{"ok", true}};
    }
    return {{"ok", false}, {"error", "Unknown command: " + command}};
  } catch (const std::exception& requestError) {
    return {{"ok", false}, {"error", requestError.what()}};
  }
}

int BackgroundService::serve() {
  const auto path = socketPath(settingsPath);
  std::filesystem::create_directories(path.parent_path());
  std::filesystem::remove(path);

  const int listener = ::socket(AF_UNIX, SOCK_STREAM, 0);
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (path.string().size() >= sizeof(address.sun_path)) {
    std::cerr << "Socket path is too long: " << path << "\n";
    return 1;
  }
  std::strncpy(address.sun_path, path.c_str(), sizeof(address.sun_path) - 1);
  if (::bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 || ::listen(listener, 8) != 0) {
    std::cerr << "Cannot listen on " << path << ": " << std::strerror(errno) << "\n";
    return 1;
  }
  std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                               std::filesystem::perm_options::replace);

  // Sign-in instructions printed by the engine go to the running job's log.
  std::streambuf* originalOutput = std::cout.rdbuf();
  JobLogBuffer jobLog([this](const std::string& line) {
    std::shared_ptr<BatchJob> current;
    {
      std::lock_guard lock(jobMutex);
      current = job;
    }
    if (current) {
      current->appendLog(line);
    }
  });
  std::cout.rdbuf(&jobLog);

  auto lastActivity = std::chrono::steady_clock::now();
  while (!shutdownRequested) {
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(listener, &readable);
    timeval timeout{5, 0};
    if (::select(listener + 1, &readable, nullptr, nullptr, &timeout) > 0) {
      const int client = ::accept(listener, nullptr, nullptr);
      if (client >= 0) {
        timeval readTimeout{10, 0};
        setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &readTimeout, sizeof(readTimeout));
        std::string request;
        char buffer[4096];
        while (request.find('\n') == std::string::npos && request.size() < maximumRequestSize) {
          const auto received = ::recv(client, buffer, sizeof(buffer), 0);
          if (received <= 0) {
            break;
          }
          request.append(buffer, static_cast<std::size_t>(received));
        }
        const auto document = nlohmann::json::parse(request.substr(0, request.find('\n')), nullptr, false);
        const std::string response =
          (document.is_object() ? handleRequest(document) : nlohmann::json{{"ok", false}, {"error", "Bad request"}})
            .dump() +
          "\n";
        ::send(client, response.data(), response.size(), 0);
        ::close(client);
        lastActivity = std::chrono::steady_clock::now();
      }
    }
    bool working;
    {
      std::lock_guard lock(jobMutex);
      working = job && job->isBusy();
    }
    if (working) {
      lastActivity = std::chrono::steady_clock::now();
    } else if (std::chrono::steady_clock::now() - lastActivity > idleShutdownTime) {
      break;
    }
  }

  std::cout.rdbuf(originalOutput);
  ::close(listener);
  std::filesystem::remove(path);
  return 0;
}

}  // namespace email_cleaner
