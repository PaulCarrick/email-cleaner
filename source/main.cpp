#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <set>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "email_cleaner/background_service.hpp"
#include "email_cleaner/google_authenticator.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/secret_store.hpp"
#include "email_cleaner/mailbox_cleaner.hpp"
#include "email_cleaner/move_journal.hpp"
#include "email_cleaner/provider_factory.hpp"
#include "email_cleaner/rule_engine.hpp"
#include "email_cleaner/time_utilities.hpp"
#include "email_cleaner/settings.hpp"

namespace {

using email_cleaner::Settings;

void printUsage() {
  std::cout << "Usage:\n"
               "  email-cleaner [clean] [--settings PATH]\n"
               "  email-cleaner preview [--settings PATH]\n"
               "  email-cleaner clean --from-preview [--settings PATH]\n"
               "  email-cleaner serve [--settings PATH]\n"
               "  email-cleaner restore [--run RUN_IDENTIFIER] [--settings PATH]\n"
               "  email-cleaner list-runs [--settings PATH]\n"
               "  email-cleaner list-moves [--settings PATH]\n"
               "  email-cleaner list-folders [--account NAME] [--settings PATH]   (default: the master account)\n"
               "  email-cleaner test-rule --rule NAME [--weeks N] [--settings PATH]\n"
               "  email-cleaner restore --selected [--settings PATH]   (record identifiers on standard input)\n"
               "  email-cleaner check-settings [--settings PATH]\n"
               "  email-cleaner test-connection --account NAME [--settings PATH]\n"
               "  email-cleaner set-secret (--account NAME | --gemini | --google-client-secret) [--settings PATH]\n"
               "  email-cleaner secret-status [--settings PATH]\n"
               "\n"
               "clean (the default) scans every account in the settings file and moves duplicate\n"
               "emails and old verification-code emails into the duplicates folder of the master\n"
               "account. Every move is logged. preview finds the same messages without moving them\n"
               "and prints them; clean --from-preview then moves exactly that list. restore moves\n"
               "logged messages back, for one run or\n"
               "for every run. Nothing is ever deleted.\n"
               "\n"
               "set-secret reads a password (or a Gemini API key) from standard input and stores it\n"
               "in the secrets file; empty input removes it. For an Outlook account it removes the\n"
               "saved sign-in, so the next run signs in again. list-runs, test-connection and\n"
               "secret-status print JSON for the settings app. serve runs the background service\n"
               "that the app uses for batch runs, window by window from today back.\n"
               "\n"
               "  --settings PATH  Settings file (default: settings.json in ~/.config/email-cleaner,\n"
               "                   or in %APPDATA%\\Email Cleaner on Windows)\n";
}

struct CommandLine {
  std::string command = "clean";
  std::string settingsPath = "~/.config/email-cleaner/settings.json";
  std::string runIdentifier;
  std::string accountName;
  bool gemini = false;
  bool googleClientSecret = false;
  bool fromPreview = false;
  bool selected = false;
  std::string ruleName;
  int weeks = 4;
};

const std::vector<std::string> knownCommands = {"clean", "preview", "serve", "list-moves", "test-rule", "list-folders",          "restore",         "list-runs",  "check-settings",
                                                "test-connection", "set-secret",     "secret-status"};

bool parseCommandLine(int argumentCount, char* argumentValues[], CommandLine& commandLine) {
  for (int argumentIndex = 1; argumentIndex < argumentCount; ++argumentIndex) {
    const std::string argument = argumentValues[argumentIndex];
    const bool hasValue = argumentIndex + 1 < argumentCount;
    if (argumentIndex == 1 && std::find(knownCommands.begin(), knownCommands.end(), argument) != knownCommands.end()) {
      commandLine.command = argument;
    } else if (argument == "--settings" && hasValue) {
      commandLine.settingsPath = argumentValues[++argumentIndex];
    } else if (argument == "--run" && hasValue) {
      commandLine.runIdentifier = argumentValues[++argumentIndex];
    } else if (argument == "--account" && hasValue) {
      commandLine.accountName = argumentValues[++argumentIndex];
    } else if (argument == "--rule" && hasValue) {
      commandLine.ruleName = argumentValues[++argumentIndex];
    } else if (argument == "--weeks" && hasValue) {
      commandLine.weeks = std::max(1, std::atoi(argumentValues[++argumentIndex]));
    } else if (argument == "--selected") {
      commandLine.selected = true;
    } else if (argument == "--from-preview") {
      commandLine.fromPreview = true;
    } else if (argument == "--gemini") {
      commandLine.gemini = true;
    } else if (argument == "--google-client-secret") {
      commandLine.googleClientSecret = true;
    } else {
      std::cerr << "Unknown argument: " << argument << "\n\n";
      return false;
    }
  }
  return true;
}

int testConnection(const Settings& settings, const std::string& accountName) {
  nlohmann::json result;
  try {
    email_cleaner::HttpClient httpClient;
    const auto& account = settings.findAccount(accountName);
    auto provider = email_cleaner::createMailProvider(httpClient, settings, account);
    result["address"] = provider->connect();
    result["folderCount"] = provider->listFolders().size();
    result["ok"] = true;
  } catch (const std::exception& error) {
    result["ok"] = false;
    result["error"] = error.what();
  }
  std::cout << result.dump() << "\n";
  return result["ok"].get<bool>() ? 0 : 1;
}

int setSecret(const Settings& settings, const CommandLine& commandLine) {
  std::string secret;
  std::getline(std::cin, secret);
  if (!secret.empty() && secret.back() == '\r') {
    secret.pop_back();
  }
  if (commandLine.gemini || commandLine.googleClientSecret) {
    const char* service =
      commandLine.gemini ? email_cleaner::geminiKeychainService : email_cleaner::googleClientSecretKeychainService;
    const char* keychainAccount =
      commandLine.gemini ? email_cleaner::geminiKeychainAccount : email_cleaner::googleClientSecretKeychainAccount;
    if (secret.empty()) {
      email_cleaner::deleteSecret(service, keychainAccount);
    } else {
      email_cleaner::writeSecret(service, keychainAccount, secret);
    }
  } else {
    const auto& account = settings.findAccount(commandLine.accountName);
    if ((account.provider == "outlook" || account.provider == "gmail") && !secret.empty()) {
      throw std::runtime_error("This account signs in through its browser sign-in; it has no password to save");
    }
    email_cleaner::saveAccountSecret(account, secret);
  }
  std::cout << (secret.empty() ? "Removed.\n" : "Saved.\n");
  return 0;
}

int printSecretStatus(const Settings& settings) {
  nlohmann::json status;
  // The app asks for the status when it opens, which is when secrets leave the Keychain (once).
  status["movedFromKeychain"] = email_cleaner::migrateSecretsFromKeychain(settings);
  status["gemini"] = !email_cleaner::readSecret(email_cleaner::geminiKeychainService,
                                                                      email_cleaner::geminiKeychainAccount)
                        .empty();
  status["googleSignInAvailable"] = email_cleaner::isGoogleSignInAvailable(settings.google);
  status["googleClientSecret"] = !email_cleaner::readSecret(
                                    email_cleaner::googleClientSecretKeychainService,
                                    email_cleaner::googleClientSecretKeychainAccount)
                                    .empty();
  status["accounts"] = nlohmann::json::object();
  for (const auto& account : settings.accounts) {
    status["accounts"][account.name] = !email_cleaner::readAccountSecret(account).empty();
  }
  std::cout << status.dump() << "\n";
  return 0;
}

// The folders of one account (the master by default), as JSON, for choosing the duplicates folder.
int printFolders(const Settings& settings, const std::string& accountName) {
  email_cleaner::HttpClient httpClient;
  const auto& account = settings.findAccount(accountName.empty() ? settings.masterAccount : accountName);
  auto provider = email_cleaner::createMailProvider(httpClient, settings, account);
  provider->connect();
  nlohmann::json folders = nlohmann::json::array();
  for (const auto& folder : provider->listFolders()) {
    folders.push_back({{"path", folder.displayPath}, {"specialUse", folder.specialUse}});
  }
  std::cout << folders.dump() << "\n";
  return 0;
}

// Moved messages that have not been moved back, newest first, for the app's Move back page.
int printMoves(const Settings& settings) {
  nlohmann::json moves = nlohmann::json::array();
  auto pending = email_cleaner::MoveJournal(settings.moveLogPath).pendingMoves({});
  std::reverse(pending.begin(), pending.end());
  for (const auto& record : pending) {
    std::string sourceAddress = record.sourceAccount;
    for (const auto& account : settings.accounts) {
      if (account.name == record.sourceAccount) {
        sourceAddress = account.emailAddress;
      }
    }
    moves.push_back({{"recordIdentifier", record.recordIdentifier},
                     {"runIdentifier", record.runIdentifier},
                     {"movedAt", record.movedAt},
                     {"reason", record.reason},
                     {"subject", record.subject},
                     {"sender", record.senderAddress},
                     {"received", record.receivedAt},
                     {"sourceAccount", sourceAddress},
                     {"sourceFolder", record.sourceFolderPath}});
  }
  std::cout << moves.dump() << "\n";
  return 0;
}

// Counts the emails from the last few weeks that a rule would act on, changing nothing.
int testRule(const Settings& settings, const std::string& ruleName, int weeks) {
  const email_cleaner::MailRule* found = nullptr;
  for (const auto& rule : settings.rules) {
    if (rule.name == ruleName) {
      found = &rule;
    }
  }
  if (found == nullptr) {
    throw std::runtime_error("There is no rule named \"" + ruleName + "\". Save the rule first.");
  }
  email_cleaner::MailRule rule = *found;
  rule.enabled = true;
  const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
  const email_cleaner::RuleEngine engine({rule}, now);

  email_cleaner::HttpClient httpClient;
  std::size_t scanned = 0;
  std::size_t matched = 0;
  nlohmann::json examples = nlohmann::json::array();
  for (const auto& account : settings.accounts) {
    if (!rule.accounts.empty() && std::find(rule.accounts.begin(), rule.accounts.end(), account.name) == rule.accounts.end()) {
      continue;
    }
    auto provider = email_cleaner::createMailProvider(httpClient, settings, account);
    std::cout << "Checking " << account.emailAddress << "…\n" << std::flush;
    provider->connect();
    auto excludedFolders = settings.excludedFolders;
    excludedFolders.push_back(provider->deletedItemsFolder().identifier);
    for (const char* virtualFolder : {"\\All", "\\Flagged", "\\Important"}) {
      excludedFolders.push_back(virtualFolder);
    }
    std::set<std::string> seenServerMessageKeys;
    for (const auto& folder : provider->listFolders()) {
      if (email_cleaner::MailboxCleaner::isExcludedFolder(folder, excludedFolders)) {
        continue;
      }
      for (const auto& message :
           provider->listMessagesBetween(folder, now - std::chrono::days(7 * weeks), now + std::chrono::days(1))) {
        if (!message.serverMessageKey.empty() && !seenServerMessageKeys.insert(message.serverMessageKey).second) {
          continue;
        }
        ++scanned;
        if (!email_cleaner::isProtectedSender(message.senderAddress, settings.protectedSenders) &&
            !engine.apply({message}).empty()) {
          ++matched;
          if (examples.size() < 20) {
            examples.push_back({{"account", account.emailAddress},
                                {"folder", message.folderPath},
                                {"sender", message.senderAddress},
                                {"subject", message.subject},
                                {"received", email_cleaner::formatIsoTimestamp(message.receivedTime)}});
          }
        }
        if (scanned % 100 == 0) {
          std::cout << "Checked " << scanned << " emails, " << matched << " match so far\n" << std::flush;
        }
      }
    }
  }
  std::cout << nlohmann::json{{"weeks", weeks}, {"scanned", scanned}, {"matched", matched}, {"examples", examples}}.dump()
            << "\n";
  return 0;
}

int printRuns(const Settings& settings) {
  nlohmann::json runs = nlohmann::json::array();
  for (const auto& run : email_cleaner::MoveJournal(settings.moveLogPath).summarizeRuns()) {
    runs.push_back(
      {{"runIdentifier", run.runIdentifier}, {"movedCount", run.movedCount}, {"restoredCount", run.restoredCount}});
  }
  std::cout << runs.dump() << "\n";
  return 0;
}

}  // namespace

int main(int argumentCount, char* argumentValues[]) {
  for (int argumentIndex = 1; argumentIndex < argumentCount; ++argumentIndex) {
    const std::string argument = argumentValues[argumentIndex];
    if (argument == "--help" || argument == "-h") {
      printUsage();
      return 0;
    }
  }
  CommandLine commandLine;
  if (!parseCommandLine(argumentCount, argumentValues, commandLine)) {
    printUsage();
    return 2;
  }

  try {
    if (commandLine.command == "serve") {
      // The background service reads the settings again for every run.
      return email_cleaner::BackgroundService(email_cleaner::expandHomeDirectory(commandLine.settingsPath)).serve();
    }
    const auto settings =
      email_cleaner::loadSettingsFromFile(email_cleaner::expandHomeDirectory(commandLine.settingsPath));
    if (commandLine.command == "check-settings") {
      std::cout << "Settings are valid.\n";
      return 0;
    }
    // Secrets saved in the Keychain by earlier versions move to the secrets file once.
    email_cleaner::migrateSecretsFromKeychain(settings);
    if (commandLine.command == "test-connection") {
      return testConnection(settings, commandLine.accountName);
    }
    if (commandLine.command == "set-secret") {
      return setSecret(settings, commandLine);
    }
    if (commandLine.command == "secret-status") {
      return printSecretStatus(settings);
    }
    if (commandLine.command == "list-runs") {
      return printRuns(settings);
    }
    if (commandLine.command == "list-folders") {
      return printFolders(settings, commandLine.accountName);
    }
    if (commandLine.command == "list-moves") {
      return printMoves(settings);
    }
    if (commandLine.command == "test-rule") {
      return testRule(settings, commandLine.ruleName, commandLine.weeks);
    }
    email_cleaner::MailboxCleaner cleaner(settings, std::cout);
    if (commandLine.command == "restore" && commandLine.selected) {
      std::vector<std::string> recordIdentifiers;
      for (std::string line; std::getline(std::cin, line);) {
        if (!line.empty() && line.back() == '\r') {
          line.pop_back();
        }
        if (!line.empty()) {
          recordIdentifiers.push_back(line);
        }
      }
      return cleaner.restoreRecords(recordIdentifiers);
    }
    if (commandLine.command == "restore") {
      return cleaner.restore(commandLine.runIdentifier);
    }
    if (commandLine.command == "preview") {
      return cleaner.preview();
    }
    return commandLine.fromPreview ? cleaner.cleanFromPreview() : cleaner.clean();
  } catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << "\n";
    return 1;
  }
}
