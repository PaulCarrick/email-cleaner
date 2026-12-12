#include "email_cleaner/secret_store.hpp"

#ifdef _WIN32
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

#include <cstdlib>
#include <fstream>
#include <mutex>
#include <set>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "email_cleaner/platform.hpp"

namespace email_cleaner {

namespace {

#ifdef _WIN32

// Security for files that only this Windows user may open: a protected list that grants the
// user, and nobody else (not even administrators by inheritance), full control. Like 0600.
class OwnerOnlySecurity {
public:
  OwnerOnlySecurity() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
      throw std::runtime_error("Cannot read this user's identity to protect the secrets file");
    }
    DWORD size = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &size);
    std::string buffer(size, '\0');
    const bool found = GetTokenInformation(token, TokenUser, buffer.data(), size, &size) != 0;
    CloseHandle(token);
    LPWSTR userText = nullptr;
    if (!found || !ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &userText)) {
      throw std::runtime_error("Cannot read this user's identity to protect the secrets file");
    }
    const std::wstring descriptorText = L"D:P(A;OICI;FA;;;" + std::wstring(userText) + L")";
    LocalFree(userText);
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(descriptorText.c_str(), SDDL_REVISION_1, &descriptor,
                                                              nullptr)) {
      throw std::runtime_error("Cannot prepare protection for the secrets file");
    }
    attributes.nLength = sizeof(attributes);
    attributes.lpSecurityDescriptor = descriptor;
    attributes.bInheritHandle = FALSE;
  }
  ~OwnerOnlySecurity() { LocalFree(descriptor); }
  OwnerOnlySecurity(const OwnerOnlySecurity&) = delete;
  OwnerOnlySecurity& operator=(const OwnerOnlySecurity&) = delete;

  SECURITY_ATTRIBUTES* securityAttributes() { return &attributes; }

  // Replaces the permissions of a file or folder that already exists.
  void apply(const std::filesystem::path& path) {
    BOOL present = FALSE;
    BOOL defaulted = FALSE;
    PACL accessList = nullptr;
    GetSecurityDescriptorDacl(descriptor, &present, &accessList, &defaulted);
    std::wstring name = path.wstring();
    SetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                          nullptr, nullptr, accessList, nullptr);
  }

private:
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  SECURITY_ATTRIBUTES attributes{};
};

// Makes the folder private once per process; files created in it afterwards inherit that.
void prepareStoreDirectory(const std::filesystem::path& directory) {
  static std::mutex preparedMutex;
  static std::set<std::filesystem::path> prepared;
  std::lock_guard lock(preparedMutex);
  if (prepared.count(directory) != 0 && std::filesystem::exists(directory)) {
    return;
  }
  std::filesystem::create_directories(directory);
  OwnerOnlySecurity().apply(directory);
  prepared.insert(directory);
}

// Holds an exclusive lock on a lock file next to the store while reading or changing it.
class StoreLock {
public:
  StoreLock() {
    prepareStoreDirectory(secretStorePath().parent_path());
    OwnerOnlySecurity security;
    const std::wstring lockPath = secretStorePath().wstring() + L".lock";
    handle = CreateFileW(lockPath.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         security.securityAttributes(), OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    OVERLAPPED whole{};
    if (handle == INVALID_HANDLE_VALUE || !LockFileEx(handle, LOCKFILE_EXCLUSIVE_LOCK, 0, MAXDWORD, MAXDWORD, &whole)) {
      throw std::runtime_error("Cannot lock the secrets file " + secretStorePath().string());
    }
  }
  ~StoreLock() {
    if (handle != INVALID_HANDLE_VALUE) {
      OVERLAPPED whole{};
      UnlockFileEx(handle, 0, MAXDWORD, MAXDWORD, &whole);
      CloseHandle(handle);
    }
  }
  StoreLock(const StoreLock&) = delete;
  StoreLock& operator=(const StoreLock&) = delete;

private:
  HANDLE handle = INVALID_HANDLE_VALUE;
};

// Creates the file readable only by this user, writes it fully and flushes it to disk.
bool writeOwnerOnlyFile(const std::filesystem::path& path, const std::string& text) {
  OwnerOnlySecurity security;
  const HANDLE handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, security.securityAttributes(), CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    return false;
  }
  DWORD written = 0;
  const bool complete = WriteFile(handle, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
                        written == text.size();
  FlushFileBuffers(handle);
  CloseHandle(handle);
  // CREATE_ALWAYS keeps the permissions of a file left by a crash, so set them again.
  security.apply(path);
  return complete;
}

#else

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

// Creates the file with owner-only permissions before anything is written to it, then flushes it.
bool writeOwnerOnlyFile(const std::filesystem::path& path, const std::string& text) {
  const int descriptor = ::open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, 0600);
  if (descriptor < 0) {
    return false;
  }
  const bool complete = ::write(descriptor, text.data(), text.size()) == static_cast<ssize_t>(text.size());
  ::fsync(descriptor);
  ::close(descriptor);
  std::filesystem::permissions(path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                               std::filesystem::perm_options::replace);
  return complete;
}

#endif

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
  auto temporaryPath = path;
  temporaryPath += ".saving";
  if (!writeOwnerOnlyFile(temporaryPath, document.dump(2))) {
    throw std::runtime_error("Cannot write the secrets file " + path.string());
  }
  std::filesystem::rename(temporaryPath, path);
}

}  // namespace

std::filesystem::path secretStorePath() {
  const char* overridePath = std::getenv("EMAIL_CLEANER_SECRETS_PATH");
  if (overridePath != nullptr && *overridePath != '\0') {
    return overridePath;
  }
  return applicationDataDirectory() / "secrets.json";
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
