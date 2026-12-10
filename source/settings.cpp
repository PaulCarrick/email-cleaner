#include "email_cleaner/settings.hpp"

#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace email_cleaner {

namespace {

void requireCondition(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error("Invalid settings: " + message);
  }
}

}  // namespace

std::filesystem::path expandHomeDirectory(const std::string& path) {
  if (!path.empty() && path.front() == '~') {
    const char* homeDirectory = std::getenv("HOME");
    requireCondition(homeDirectory != nullptr, "HOME is not set, so \"~\" cannot be expanded");
    return std::filesystem::path(homeDirectory) / path.substr(path.size() > 1 && path[1] == '/' ? 2 : 1);
  }
  return std::filesystem::path(path);
}

Settings parseSettings(const std::string& jsonText) {
  nlohmann::json document;
  try {
    document = nlohmann::json::parse(jsonText);
  } catch (const nlohmann::json::parse_error& error) {
    throw std::runtime_error(std::string("Invalid settings JSON: ") + error.what());
  }

  Settings settings;
  try {
    settings.applicationClientIdentifier = document.at("applicationClientIdentifier").get<std::string>();
    settings.tenant = document.value("tenant", std::string("common"));
    settings.masterAccount = document.at("masterAccount").get<std::string>();
    for (const auto& accountDocument : document.at("accounts")) {
      settings.accounts.push_back(AccountSettings{
        accountDocument.at("name").get<std::string>(),
        accountDocument.value("emailAddress", std::string()),
      });
    }
    settings.duplicatesFolderName = document.value("duplicatesFolderName", std::string("Duplicates"));
    settings.verificationCodeMaximumAgeDays = document.value("verificationCodeMaximumAgeDays", 7);
    settings.duplicateTimeWindowMinutes = document.value("duplicateTimeWindowMinutes", 10);
    settings.excludedFolders = document.value("excludedFolders", std::vector<std::string>{});
    settings.verificationPhrases = document.value("verificationPhrases", std::vector<std::string>{});
    settings.tokenCacheDirectory =
      expandHomeDirectory(document.value("tokenCacheDirectory", std::string("~/.config/email-cleaner/tokens")));
  } catch (const nlohmann::json::exception& error) {
    throw std::runtime_error(std::string("Invalid settings: ") + error.what());
  }

  requireCondition(!settings.applicationClientIdentifier.empty(), "applicationClientIdentifier is empty");
  requireCondition(!settings.accounts.empty(), "at least one account is required");
  requireCondition(!settings.duplicatesFolderName.empty(), "duplicatesFolderName is empty");
  requireCondition(settings.verificationCodeMaximumAgeDays >= 0, "verificationCodeMaximumAgeDays is negative");
  requireCondition(settings.duplicateTimeWindowMinutes >= 0, "duplicateTimeWindowMinutes is negative");

  std::set<std::string> accountNames;
  for (const auto& account : settings.accounts) {
    requireCondition(!account.name.empty(), "an account has an empty name");
    requireCondition(accountNames.insert(account.name).second, "account name \"" + account.name + "\" is repeated");
  }
  requireCondition(
    accountNames.count(settings.masterAccount) == 1,
    "masterAccount \"" + settings.masterAccount + "\" is not one of the accounts");

  // The duplicates folder must never be scanned, or moved messages would be found again.
  bool duplicatesFolderExcluded = false;
  for (const auto& folderName : settings.excludedFolders) {
    if (folderName == settings.duplicatesFolderName) {
      duplicatesFolderExcluded = true;
    }
  }
  if (!duplicatesFolderExcluded) {
    settings.excludedFolders.push_back(settings.duplicatesFolderName);
  }

  return settings;
}

Settings loadSettingsFromFile(const std::filesystem::path& settingsPath) {
  std::ifstream settingsStream(settingsPath);
  if (!settingsStream) {
    throw std::runtime_error("Cannot open settings file: " + settingsPath.string());
  }
  std::stringstream buffer;
  buffer << settingsStream.rdbuf();
  return parseSettings(buffer.str());
}

}  // namespace email_cleaner
