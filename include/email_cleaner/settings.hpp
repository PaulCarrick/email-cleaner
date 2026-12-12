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
  // When set (1 to 99), look-alike pairs are compared word by word first: at or above the match
  // threshold they match without Gemini, below this level they do not match, and only scores in
  // between are sent to Gemini. 0 (empty) sends every look-alike pair to Gemini.
  int smartMatchLevel = 0;
};

struct GoogleSettings {
  std::string applicationClientIdentifier;
};

// Where the Google OAuth client secret is kept. Google treats desktop-app secrets as
// non-confidential, but it is kept out of the settings file like every other secret.
inline constexpr const char* googleClientSecretKeychainService = "email-cleaner-google-client";
inline constexpr const char* googleClientSecretKeychainAccount = "client-secret";

// One condition of a rule. Text fields ("sender" matches the address or name, "recipient",
// "subject", "body") match when they contain any of the comma-separated values, ignoring case.
// "olderThanDays" matches emails received more than that many days ago. "hasAttachments" matches
// emails with ("true") or without ("false") attachments, and "flagged" flagged or starred emails
// ("true") or the others ("false").
struct RuleCondition {
  std::string field;
  std::string value;
};

// An Outlook-style rule: when all its conditions match, its action is applied.
struct MailRule {
  std::string name;
  bool enabled = true;
  // Account names the rule applies to; empty means every account.
  std::vector<std::string> accounts;
  std::vector<RuleCondition> conditions;
  std::string action = "move";  // "move", "delete", "archive" or "junk"
  std::string folder;           // For "move": the destination folder path in the same account.
  // When this rule matches, later rules are not checked for that email.
  bool stopProcessing = true;
};

struct Settings {
  std::string masterAccount;
  std::vector<AccountSettings> accounts;
  std::string duplicatesFolderName = "Cleanup";
  // True: everything goes to the duplicates folder in the master account. False: each account
  // moves its own duplicates to the duplicates folder in that same account.
  bool duplicatesInMasterAccount = true;
  std::vector<std::string> excludedFolders;
  // Senders whose email is never cleaned: an address (news@shop.com) or a domain (shop.com or
  // @shop.com, which also covers its subdomains).
  std::vector<std::string> protectedSenders;
  // Flagged (starred) email is never moved as a duplicate or old verification code. Rules still
  // apply to it, so a rule can use the Flagged condition.
  bool protectFlaggedEmails = true;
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
  // Rules, checked top to bottom in the same pass as duplicates.
  std::vector<MailRule> rules;

  const AccountSettings& findAccount(const std::string& accountName) const;
};

// True when the sender address matches an entry of the protected senders list.
bool isProtectedSender(const std::string& senderAddress, const std::vector<std::string>& protectedSenders);

// Reads and validates settings from a JSON file. Throws std::runtime_error on invalid input.
Settings loadSettingsFromFile(const std::filesystem::path& settingsPath);

// Parses and validates settings from JSON text. Throws std::runtime_error on invalid input.
Settings parseSettings(const std::string& jsonText);

// Expands a leading "~" to the home folder. "~/.config/email-cleaner" is Email Cleaner's own
// folder (see applicationDataDirectory), which on Windows is %APPDATA%\Email Cleaner.
std::filesystem::path expandHomeDirectory(const std::string& path);

}  // namespace email_cleaner
