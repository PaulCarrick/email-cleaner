#include "email_cleaner/platform.hpp"

#include <cstdlib>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#else
#include <spawn.h>
#include <sys/types.h>

extern char** environ;
#endif

namespace email_cleaner {

#ifdef _WIN32

namespace {

std::filesystem::path knownFolder(const KNOWNFOLDERID& folderIdentifier, const char* description) {
  PWSTR folderPath = nullptr;
  if (SHGetKnownFolderPath(folderIdentifier, KF_FLAG_DEFAULT, nullptr, &folderPath) != S_OK) {
    CoTaskMemFree(folderPath);
    throw std::runtime_error(std::string("Cannot find the ") + description + " folder");
  }
  std::filesystem::path result(folderPath);
  CoTaskMemFree(folderPath);
  return result;
}

std::wstring toWide(const std::string& text) {
  if (text.empty()) {
    return {};
  }
  const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
  std::wstring wide(static_cast<std::size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
  return wide;
}

}  // namespace

std::filesystem::path homeDirectory() {
  return knownFolder(FOLDERID_Profile, "user profile");
}

std::filesystem::path applicationDataDirectory() {
  return knownFolder(FOLDERID_RoamingAppData, "application data") / L"Email Cleaner";
}

std::tm toLocalTime(std::time_t seconds) {
  std::tm local{};
  localtime_s(&local, &seconds);
  return local;
}

void setEnvironmentVariable(const std::string& name, const std::string& value) {
  _putenv_s(name.c_str(), value.c_str());
}

void removeEnvironmentVariable(const std::string& name) {
  _putenv_s(name.c_str(), "");
}

void openInBrowser(const std::string& url) {
  ShellExecuteW(nullptr, L"open", toWide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

#else

std::filesystem::path homeDirectory() {
  const char* home = std::getenv("HOME");
  if (home == nullptr || *home == '\0') {
    throw std::runtime_error("HOME is not set, so the home folder cannot be found");
  }
  return home;
}

std::filesystem::path applicationDataDirectory() {
  return homeDirectory() / ".config" / "email-cleaner";
}

std::tm toLocalTime(std::time_t seconds) {
  std::tm local{};
  localtime_r(&seconds, &local);
  return local;
}

void setEnvironmentVariable(const std::string& name, const std::string& value) {
  ::setenv(name.c_str(), value.c_str(), 1);
}

void removeEnvironmentVariable(const std::string& name) {
  ::unsetenv(name.c_str());
}

void openInBrowser(const std::string& url) {
#ifdef __APPLE__
  const char* program = "open";
#else
  const char* program = "xdg-open";
#endif
  std::string programName = program;
  std::string argument = url;
  char* arguments[] = {programName.data(), argument.data(), nullptr};
  pid_t processIdentifier = 0;
  posix_spawnp(&processIdentifier, program, nullptr, nullptr, arguments, environ);
}

#endif

}  // namespace email_cleaner
