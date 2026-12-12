#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace email_cleaner {

struct AccountSettings {
  std::string name;
  std::string emailAddress;
  // Which vendor or platform provider reaches this account, such as "microsoft-graph".
  std::string provider;
  // Provider-specific options, passed through to the provider unchanged.
  nlohmann::json providerSettings = nlohmann::json::object();
};

struct MicrosoftSettings {
  std::string applicationClientIdentifier;
  std::string tenant = "common";
};

// Where the Gemini API key is filed in the secrets file (and was in the Keychain before) when no
// environment variable is set.
inline constexpr const char* geminiKeychainService = "email-cleaner-gemini";
inline constexpr const char* geminiKeychainAccount = "api-key";

struct GeminiSettings {
  bool enabled = false;
  std::string model = "gemini-flash-latest";
  std::string apiKeyEnvironmentVariable = "GEMINI_API_KEY";
  int maximumCharactersPerMessage = 4000;
};

struct GoogleSettings {
  std::string applicationClientIdentifier;
};

// Where the Google OAuth client secret is kept. Google treats desktop-app secrets as
// non-confidential, but it is kept out of the settings file like every other secret.
inline constexpr const char* googleClientSecretKeychainService = "email-cleaner-google-client";
inline constexpr const char* googleClientSecretKeychainAccount = "client-secret";

struct Settings {
  std::string masterAccount;
  std::vector<AccountSettings> accounts;
  std::string duplicatesFolderName = "Duplicates";
  std::vector<std::string> excludedFolders;
  int verificationCodeMaximumAgeDays = 7;
  std::vector<std::string> verificationPhrases;
  GeminiSettings gemini;
  MicrosoftSettings microsoft;
  GoogleSettings google;
  std::filesystem::path moveLogPath;
  // Size of the date windows a batch run works through, newest first: "day", "week" or "month".
  std::string batchWindow = "week";
  // How many results the service hands to the app at a time, and how many a page shows.
  int resultsPerPage = 20;
  // Bodies that are not identical count as duplicates when at least this percentage of them
  // matches, by word-by-word comparison or by Gemini's score.
  int matchThreshold = 90;

  const AccountSettings& findAccount(const std::string& accountName) const;
};

// Reads and validates settings from a JSON file. Throws std::runtime_error on invalid input.
Settings loadSettingsFromFile(const std::filesystem::path& settingsPath);

// Parses and validates settings from JSON text. Throws std::runtime_error on invalid input.
Settings parseSettings(const std::string& jsonText);

// Expands a leading "~" to the HOME directory.
std::filesystem::path expandHomeDirectory(const std::string& path);

}  // namespace email_cleaner
