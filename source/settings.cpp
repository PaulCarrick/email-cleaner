#include "email_cleaner/settings.hpp"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

#include "email_cleaner/platform.hpp"

namespace email_cleaner {

namespace {

void requireCondition(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error("Invalid settings: " + message);
  }
}

bool isPlainAscii(const std::string& text) {
  for (const unsigned char character : text) {
    if (character < 0x20 || character > 0x7E) {
      return false;
    }
  }
  return true;
}

const std::vector<std::string> defaultExcludedFolders = {"\\Trash", "\\Junk", "Deleted Items", "Junk Email"};

const std::vector<std::string> defaultVerificationPhrases = {
  "verification code", "verify your",   "one-time passcode",    "one-time password", "one time code",
  "security code",     "sign-in code",  "login code",           "confirmation code", "authentication code",
  "your code is",
};

}  // namespace

std::filesystem::path expandHomeDirectory(const std::string& path) {
  // "~/.config/email-cleaner" names Email Cleaner's own folder on every system, so one settings
  // file works on a Mac and on Windows (where that folder is %APPDATA%\Email Cleaner).
  const std::string applicationFolder = "~/.config/email-cleaner";
  if (path.compare(0, applicationFolder.size(), applicationFolder) == 0 &&
      (path.size() == applicationFolder.size() || path[applicationFolder.size()] == '/' ||
       path[applicationFolder.size()] == '\\')) {
    const std::string rest = path.size() > applicationFolder.size() ? path.substr(applicationFolder.size() + 1) : "";
    return rest.empty() ? applicationDataDirectory() : applicationDataDirectory() / std::filesystem::path(rest);
  }
  if (!path.empty() && path.front() == '~') {
    const std::string rest = path.substr(path.size() > 1 && (path[1] == '/' || path[1] == '\\') ? 2 : 1);
    return homeDirectory() / std::filesystem::path(rest);
  }
  return std::filesystem::path(path);
}

bool isProtectedSender(const std::string& senderAddress, const std::vector<std::string>& protectedSenders) {
  std::string address;
  for (const unsigned char character : senderAddress) {
    address.push_back(static_cast<char>(std::tolower(character)));
  }
  for (const auto& entry : protectedSenders) {
    std::string protectedEntry;
    for (const unsigned char character : entry) {
      if (!std::isspace(character)) {
        protectedEntry.push_back(static_cast<char>(std::tolower(character)));
      }
    }
    if (protectedEntry.empty()) {
      continue;
    }
    if (protectedEntry.find('@') != std::string::npos && protectedEntry.front() != '@') {
      if (address == protectedEntry) {
        return true;
      }
      continue;
    }
    // A domain: the address ends with "@domain" or ".domain".
    const std::string domain = protectedEntry.front() == '@' ? protectedEntry.substr(1) : protectedEntry;
    const auto endsWith = [&](const std::string& suffix) {
      return address.size() >= suffix.size() && address.compare(address.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    if (endsWith("@" + domain) || endsWith("." + domain)) {
      return true;
    }
  }
  return false;
}

const AccountSettings& Settings::findAccount(const std::string& accountName) const {
  for (const auto& account : accounts) {
    if (account.name == accountName) {
      return account;
    }
  }
  throw std::runtime_error("No account named \"" + accountName + "\" in the settings");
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
    settings.masterAccount = document.at("masterAccount").get<std::string>();
    for (const auto& accountDocument : document.at("accounts")) {
      AccountSettings account;
      account.name = accountDocument.at("name").get<std::string>();
      account.emailAddress = accountDocument.at("emailAddress").get<std::string>();
      account.provider = accountDocument.value("provider", std::string("outlook"));
      account.providerSettings = accountDocument.value("providerSettings", nlohmann::json::object());
      settings.accounts.push_back(std::move(account));
    }
    settings.duplicatesFolderName = document.value("duplicatesFolderName", std::string("Cleanup"));
    settings.duplicatesInMasterAccount = document.value("duplicatesInMasterAccount", true);
    settings.excludedFolders = document.value("excludedFolders", defaultExcludedFolders);
    settings.protectedSenders = document.value("protectedSenders", std::vector<std::string>{});
    settings.protectFlaggedEmails = document.value("protectFlaggedEmails", true);
    settings.verificationCodeMaximumAgeDays = document.value("verificationCodeMaximumAgeDays", 7);
    settings.verificationPhrases = document.value("verificationPhrases", defaultVerificationPhrases);

    const auto geminiDocument = document.value("gemini", nlohmann::json::object());
    settings.gemini.enabled = geminiDocument.value("enabled", false);
    settings.gemini.model = geminiDocument.value("model", settings.gemini.model);
    settings.gemini.apiKeyEnvironmentVariable =
      geminiDocument.value("apiKeyEnvironmentVariable", settings.gemini.apiKeyEnvironmentVariable);
    settings.gemini.maximumCharactersPerMessage =
      geminiDocument.value("maximumCharactersPerMessage", settings.gemini.maximumCharactersPerMessage);
    const auto smartLevel = geminiDocument.find("smartMatchLevel");
    settings.gemini.smartMatchLevel =
      smartLevel != geminiDocument.end() && smartLevel->is_number_integer() ? smartLevel->get<int>() : 0;

    const auto microsoftDocument = document.value("microsoft", nlohmann::json::object());
    settings.microsoft.applicationClientIdentifier =
      microsoftDocument.value("applicationClientIdentifier", std::string());
    settings.microsoft.tenant = microsoftDocument.value("tenant", settings.microsoft.tenant);

    const auto googleDocument = document.value("google", nlohmann::json::object());
    settings.google.applicationClientIdentifier = googleDocument.value("applicationClientIdentifier", std::string());

    settings.batchWindow = document.value("batchWindow", settings.batchWindow);
    settings.resultsPerPage = document.value("resultsPerPage", settings.resultsPerPage);
    settings.matchThreshold = document.value("matchThreshold", settings.matchThreshold);
    for (const auto& ruleDocument : document.value("rules", nlohmann::json::array())) {
      MailRule rule;
      rule.name = ruleDocument.value("name", std::string());
      rule.enabled = ruleDocument.value("enabled", true);
      rule.accounts = ruleDocument.value("accounts", std::vector<std::string>{});
      for (const auto& conditionDocument : ruleDocument.value("conditions", nlohmann::json::array())) {
        const auto& valueDocument = conditionDocument.value("value", nlohmann::json(""));
        rule.conditions.push_back({conditionDocument.value("field", std::string()),
                                   valueDocument.is_string() ? valueDocument.get<std::string>() : valueDocument.dump()});
      }
      rule.action = ruleDocument.value("action", std::string("move"));
      rule.folder = ruleDocument.value("folder", std::string());
      rule.stopProcessing = ruleDocument.value("stopProcessing", true);
      settings.rules.push_back(std::move(rule));
    }
    settings.moveLogPath =
      expandHomeDirectory(document.value("moveLogPath", std::string("~/.config/email-cleaner/move-log.jsonl")));
  } catch (const nlohmann::json::exception& error) {
    throw std::runtime_error(std::string("Invalid settings: ") + error.what());
  }

  requireCondition(!settings.accounts.empty(), "at least one account is required");
  requireCondition(!settings.duplicatesFolderName.empty(), "duplicatesFolderName is empty");
  requireCondition(isPlainAscii(settings.duplicatesFolderName),
                   "duplicatesFolderName must use plain ASCII characters");
  requireCondition(settings.batchWindow == "day" || settings.batchWindow == "week" || settings.batchWindow == "month",
                   "batchWindow must be day, week or month");
  requireCondition(settings.matchThreshold >= 1 && settings.matchThreshold <= 100, "matchThreshold must be 1 to 100");
  requireCondition(settings.gemini.smartMatchLevel >= 0 && settings.gemini.smartMatchLevel < settings.matchThreshold,
                   "gemini.smartMatchLevel must be empty or below the match threshold (" +
                     std::to_string(settings.matchThreshold) + "%)");
  requireCondition(settings.resultsPerPage >= 1 && settings.resultsPerPage <= 500, "resultsPerPage must be 1 to 500");
  requireCondition(settings.verificationCodeMaximumAgeDays >= 0, "verificationCodeMaximumAgeDays is negative");
  requireCondition(settings.gemini.maximumCharactersPerMessage > 0, "gemini.maximumCharactersPerMessage must be positive");

  std::set<std::string> accountNames;
  bool usesMicrosoftSignIn = false;
  for (const auto& account : settings.accounts) {
    requireCondition(!account.name.empty(), "an account has an empty name");
    requireCondition(account.name.find_first_of("/\\") == std::string::npos,
                     "account name \"" + account.name + "\" must not contain slashes");
    requireCondition(!account.emailAddress.empty(), "account \"" + account.name + "\" has no emailAddress");
    requireCondition(accountNames.insert(account.name).second, "account name \"" + account.name + "\" is repeated");
    if (account.provider == "outlook") {
      usesMicrosoftSignIn = true;
    } else if (account.provider == "gmail") {
      // Signs in with Google; whether this build can do that is checked when signing in.
    } else if (account.provider == "imap") {
      requireCondition(account.providerSettings.is_object() &&
                         !account.providerSettings.value("host", std::string()).empty(),
                       "account \"" + account.name + "\" uses provider imap and needs providerSettings.host");
      requireCondition(account.providerSettings.value("host", std::string()) != "imap.gmail.com",
                       "account \"" + account.name +
                         "\" is a Gmail account; Gmail uses Sign in with Google (provider gmail), not an app password");
      requireCondition(!account.providerSettings.contains("password"),
                       "account \"" + account.name +
                         "\" has a password in the settings file; store it in the Keychain instead");
    } else {
      requireCondition(false, "account \"" + account.name + "\" has unknown provider \"" + account.provider +
                                "\" (supported: outlook, gmail, imap)");
    }
  }
  requireCondition(accountNames.count(settings.masterAccount) == 1,
                   "masterAccount \"" + settings.masterAccount + "\" is not one of the accounts");
  if (usesMicrosoftSignIn) {
    requireCondition(!settings.microsoft.applicationClientIdentifier.empty(),
                     "microsoft.applicationClientIdentifier is required for Outlook accounts");
  }


  std::set<std::string> ruleNames;
  const std::set<std::string> knownFields = {"sender", "recipient", "subject", "body", "olderThanDays", "hasAttachments", "flagged"};
  for (const auto& rule : settings.rules) {
    requireCondition(!rule.name.empty(), "every rule needs a name");
    requireCondition(ruleNames.insert(rule.name).second, "rule name \"" + rule.name + "\" is repeated");
    requireCondition(rule.action == "move" || rule.action == "delete" || rule.action == "archive" || rule.action == "junk",
                     "rule \"" + rule.name + "\" has an unknown action \"" + rule.action + "\"");
    requireCondition(rule.action != "move" || !rule.folder.empty(),
                     "rule \"" + rule.name + "\" moves email but has no folder");
    // A rule without conditions would match every email.
    requireCondition(!rule.conditions.empty(), "rule \"" + rule.name + "\" needs at least one condition");
    for (const auto& condition : rule.conditions) {
      requireCondition(knownFields.count(condition.field) == 1,
                       "rule \"" + rule.name + "\" has an unknown condition \"" + condition.field + "\"");
      requireCondition(!condition.value.empty(), "rule \"" + rule.name + "\" has an empty condition");
    }
    for (const auto& accountName : rule.accounts) {
      requireCondition(accountNames.count(accountName) == 1,
                       "rule \"" + rule.name + "\" names an unknown account \"" + accountName + "\"");
    }
  }

  // The duplicates folder is never scanned, or moved messages would be found again.
  settings.excludedFolders.push_back(settings.duplicatesFolderName);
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
