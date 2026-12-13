#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <nlohmann/json.hpp>

#include "email_cleaner/batch_job.hpp"
#include "email_cleaner/http_client.hpp"

namespace email_cleaner {

// The background service: a process that keeps running after the app closes, accepts requests
// on a local socket (one JSON line in, one JSON line out), and runs one batch job at a time.
// It stops on its own after a long idle period; the app starts it again when needed.
class BackgroundService {
public:
  explicit BackgroundService(std::filesystem::path settingsPath);
  ~BackgroundService();

  // Listens until shut down or idle; returns the exit status.
  int serve();

  // Handles one request; exposed for tests.
  nlohmann::json handleRequest(const nlohmann::json& request);

  static std::filesystem::path socketPath(const std::filesystem::path& settingsPath);

private:
  nlohmann::json startJob(const std::string& modeText, const std::string& period);
  void joinFinishedWorker();
  // True when the job is a recent preview of this period, made with the settings as they are now.
  bool previewIsReusable(const std::string& period) const;

  std::filesystem::path settingsPath;
  HttpClient httpClient;
  std::mutex jobMutex;
  std::shared_ptr<BatchJob> job;
  std::string jobSettingsText;  // The settings file as it was when the job started.
  std::thread worker;
  bool shutdownRequested = false;
};

}  // namespace email_cleaner
