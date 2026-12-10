#include <algorithm>
#include <exception>
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "email_cleaner/http_client.hpp"
#include "email_cleaner/keychain.hpp"
#include "email_cleaner/mailbox_cleaner.hpp"
#include "email_cleaner/move_journal.hpp"
#include "email_cleaner/provider_factory.hpp"
#include "email_cleaner/settings.hpp"

namespace {

using email_cleaner::Settings;

void printUsage() {
  std::cout << "Usage:\n"
               "  email-cleaner [clean] [--settings PATH]\n"
               "  email-cleaner restore [--run RUN_IDENTIFIER] [--settings PATH]\n"
               "  email-cleaner list-runs [--settings PATH]\n"
               "  email-cleaner check-settings [--settings PATH]\n"
               "  email-cleaner test-connection --account NAME [--settings PATH]\n"
               "  email-cleaner set-secret (--account NAME | --gemini) [--settings PATH]\n"
               "  email-cleaner secret-status [--settings PATH]\n"
               "\n"
               "clean (the default) scans every account in the settings file and moves duplicate\n"
               "emails and old verification-code emails into the duplicates folder of the master\n"
               "account. Every move is logged. restore moves logged messages back, for one run or\n"
               "for every run. Nothing is ever deleted.\n"
               "\n"
               "set-secret reads a password (or a Gemini API key) from standard input and stores it\n"
               "in the macOS Keychain; empty input removes it. For an Outlook account it removes the\n"
               "saved sign-in, so the next run signs in again. list-runs, test-connection and\n"
               "secret-status print JSON for the settings app.\n"
               "\n"
               "  --settings PATH  Settings file (default: ~/.config/email-cleaner/settings.json)\n";
}

struct CommandLine {
  std::string command = "clean";
  std::string settingsPath = "~/.config/email-cleaner/settings.json";
  std::string runIdentifier;
  std::string accountName;
  bool gemini = false;
};

const std::vector<std::string> knownCommands = {"clean",          "restore",         "list-runs",  "check-settings",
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
    } else if (argument == "--gemini") {
      commandLine.gemini = true;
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
  email_cleaner::KeychainLocation location;
  if (commandLine.gemini) {
    location = {email_cleaner::geminiKeychainService, email_cleaner::geminiKeychainAccount};
  } else {
    const auto& account = settings.findAccount(commandLine.accountName);
    location = email_cleaner::keychainLocationForAccount(account);
    if (account.provider == "outlook" && !secret.empty()) {
      throw std::runtime_error("Outlook accounts sign in through Microsoft; they have no password to save");
    }
  }
  if (secret.empty()) {
    email_cleaner::deletePasswordFromKeychain(location.service, location.account);
    std::cout << "Removed.\n";
  } else {
    email_cleaner::writePasswordToKeychain(location.service, location.account, secret);
    std::cout << "Saved.\n";
  }
  return 0;
}

int printSecretStatus(const Settings& settings) {
  nlohmann::json status;
  status["gemini"] = !email_cleaner::readPasswordFromKeychainIfPresent(email_cleaner::geminiKeychainService,
                                                                      email_cleaner::geminiKeychainAccount)
                        .empty();
  status["accounts"] = nlohmann::json::object();
  for (const auto& account : settings.accounts) {
    const auto location = email_cleaner::keychainLocationForAccount(account);
    status["accounts"][account.name] =
      !email_cleaner::readPasswordFromKeychainIfPresent(location.service, location.account).empty();
  }
  std::cout << status.dump() << "\n";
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
    const auto settings =
      email_cleaner::loadSettingsFromFile(email_cleaner::expandHomeDirectory(commandLine.settingsPath));
    if (commandLine.command == "check-settings") {
      std::cout << "Settings are valid.\n";
      return 0;
    }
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
    email_cleaner::MailboxCleaner cleaner(settings, std::cout);
    return commandLine.command == "restore" ? cleaner.restore(commandLine.runIdentifier) : cleaner.clean();
  } catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << "\n";
    return 1;
  }
}
