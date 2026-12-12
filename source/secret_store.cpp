#include "email_cleaner/secret_store.hpp"

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <cstdlib>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "email_cleaner/settings.hpp"

namespace email_cleaner {

namespace {

// Holds an exclusive lock on a lock file next to the store while reading or changing it.
class StoreLock {
public:
  StoreLock() {
    const auto directory = secretStorePath().parent_path();
    std::filesystem::create_directories(directory);
    std::filesystem::permissions(directory, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace);
    descriptor = ::open((secretStorePath().string() + ".lock").c_str(), O_CREAT | O_RDWR, 0600);
    if (descriptor < 0 || ::flock(descriptor, LOCK_EX) != 0) {
      throw std::runtime_error("Cannot lock the secrets file " + secretStorePath().string());
    }
  }
  ~StoreLock() {
    if (descriptor >= 0) {
      ::flock(descriptor, LOCK_UN);
      ::close(descriptor);
    }
  }
  StoreLock(const StoreLock&) = delete;
  StoreLock& operator=(const StoreLock&) = delete;

private:
  int descriptor = -1;
};

nlohmann::json loadStore() {
  std::ifstream stream(secretStorePath());
  if (!stream) {
    return {{"version", 1}, {"secrets", nlohmann::json::object()}};
  }
  auto document = nlohmann::json::parse(stream, nullptr, false);
  if (!document.is_object()) {
    throw std::runtime_error("The secrets file " + secretStorePath().string() + " is damaged");
  }
  if (!document.contains("secrets")) {
    document["secrets"] = nlohmann::json::object();
  }
  return document;
}

void saveStore(const nlohmann::json& document) {
  const auto path = secretStorePath();
  const auto temporaryPath = path.string() + ".saving";
  // Create the file with owner-only permissions before anything is written to it.
  const int descriptor = ::open(temporaryPath.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0600);
  if (descriptor < 0) {
    throw std::runtime_error("Cannot write the secrets file " + path.string());
  }
  const std::string text = document.dump(2);
  const bool written = ::write(descriptor, text.data(), text.size()) == static_cast<ssize_t>(text.size());
  ::fsync(descriptor);
  ::close(descriptor);
  if (!written) {
    throw std::runtime_error("Cannot write the secrets file " + path.string());
  }
  std::filesystem::permissions(temporaryPath, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                               std::filesystem::perm_options::replace);
  std::filesystem::rename(temporaryPath, path);
}

}  // namespace

std::filesystem::path secretStorePath() {
  const char* overridePath = std::getenv("EMAIL_CLEANER_SECRETS_PATH");
  if (overridePath != nullptr && *overridePath != '\0') {
    return overridePath;
  }
  return expandHomeDirectory("~/.config/email-cleaner/secrets.json");
}

std::string readSecret(const std::string& service, const std::string& account) {
  StoreLock lock;
  const auto document = loadStore();
  const auto& secrets = document["secrets"];
  if (!secrets.contains(service) || !secrets[service].contains(account)) {
    return {};
  }
  return secrets[service][account].get<std::string>();
}

void writeSecret(const std::string& service, const std::string& account, const std::string& secret) {
  StoreLock lock;
  auto document = loadStore();
  if (secret.empty()) {
    if (document["secrets"].contains(service)) {
      document["secrets"][service].erase(account);
      if (document["secrets"][service].empty()) {
        document["secrets"].erase(service);
      }
    }
  } else {
    document["secrets"][service][account] = secret;
  }
  saveStore(document);
}

void deleteSecret(const std::string& service, const std::string& account) {
  writeSecret(service, account, {});
}

bool secretsMigratedFromKeychain() {
  StoreLock lock;
  return loadStore().value("migratedFromKeychain", false);
}

void markSecretsMigratedFromKeychain() {
  StoreLock lock;
  auto document = loadStore();
  document["migratedFromKeychain"] = true;
  saveStore(document);
}

}  // namespace email_cleaner
