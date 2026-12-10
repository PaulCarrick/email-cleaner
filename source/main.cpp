#include <exception>
#include <iostream>
#include <string>

#include "email_cleaner/mailbox_cleaner.hpp"
#include "email_cleaner/settings.hpp"

namespace {

void printUsage() {
  std::cout << "Usage:\n"
               "  email-cleaner [--settings PATH]\n"
               "  email-cleaner restore [--run RUN_IDENTIFIER] [--settings PATH]\n"
               "\n"
               "Without a command, scans every account in the settings file and moves duplicate\n"
               "emails and old verification-code emails into the duplicates folder of the master\n"
               "account. Every move is logged. \"restore\" moves logged messages back to where\n"
               "they came from, for one run or for every run. Nothing is ever deleted.\n"
               "\n"
               "  --settings PATH  Settings file (default: ~/.config/email-cleaner/settings.json)\n"
               "  --run ID         Restore only the run with this identifier\n"
               "  --help           Show this help\n";
}

}  // namespace

int main(int argumentCount, char* argumentValues[]) {
  std::string settingsPath = "~/.config/email-cleaner/settings.json";
  std::string command = "clean";
  std::string runIdentifier;

  for (int argumentIndex = 1; argumentIndex < argumentCount; ++argumentIndex) {
    const std::string argument = argumentValues[argumentIndex];
    if (argument == "restore" && argumentIndex == 1) {
      command = "restore";
    } else if (argument == "--settings" && argumentIndex + 1 < argumentCount) {
      settingsPath = argumentValues[++argumentIndex];
    } else if (argument == "--run" && argumentIndex + 1 < argumentCount && command == "restore") {
      runIdentifier = argumentValues[++argumentIndex];
    } else if (argument == "--help" || argument == "-h") {
      printUsage();
      return 0;
    } else {
      std::cerr << "Unknown argument: " << argument << "\n\n";
      printUsage();
      return 2;
    }
  }

  try {
    const auto settings = email_cleaner::loadSettingsFromFile(email_cleaner::expandHomeDirectory(settingsPath));
    email_cleaner::MailboxCleaner cleaner(settings, std::cout);
    return command == "restore" ? cleaner.restore(runIdentifier) : cleaner.clean();
  } catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << "\n";
    return 1;
  }
}
