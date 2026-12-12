#pragma once

#include <ctime>
#include <filesystem>
#include <string>

namespace email_cleaner {

// The few things that differ between macOS, Linux and Windows, kept in one place.

// The user's home folder: HOME on macOS and Linux, the user profile folder on Windows.
std::filesystem::path homeDirectory();

// Where Email Cleaner keeps its settings, secrets, logs and the background service socket:
// ~/.config/email-cleaner on macOS and Linux, %APPDATA%\Email Cleaner on Windows.
std::filesystem::path applicationDataDirectory();

// The local calendar time for a moment (localtime_r, or localtime_s on Windows).
std::tm toLocalTime(std::time_t seconds);

// Sets or removes an environment variable of this process.
void setEnvironmentVariable(const std::string& name, const std::string& value);
void removeEnvironmentVariable(const std::string& name);

// Opens a web page in the default browser without going through a shell.
void openInBrowser(const std::string& url);

}  // namespace email_cleaner
