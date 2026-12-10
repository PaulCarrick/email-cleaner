#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace email_cleaner {

struct AccountSettings {
  std::string name;
  std::string emailAddress;
};

struct Settings {
  std::string applicationClientIdentifier;
  std::string tenant = "common";
  std::string masterAccount;
  std::vector<AccountSettings> accounts;
  std::string duplicatesFolderName = "Duplicates";
  int verificationCodeMaximumAgeDays = 7;
  int duplicateTimeWindowMinutes = 10;
  std::vector<std::string> excludedFolders;
  std::vector<std::string> verificationPhrases;
  std::filesystem::path tokenCacheDirectory;
};

// Reads and validates settings from a JSON file. Throws std::runtime_error on invalid input.
Settings loadSettingsFromFile(const std::filesystem::path& settingsPath);

// Parses and validates settings from JSON text. Throws std::runtime_error on invalid input.
Settings parseSettings(const std::string& jsonText);

// Expands a leading "~" to the HOME directory.
std::filesystem::path expandHomeDirectory(const std::string& path);

}  // namespace email_cleaner
