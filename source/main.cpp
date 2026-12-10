#include <exception>
#include <iostream>
#include <string>

#include "email_cleaner/mailbox_cleaner.hpp"
#include "email_cleaner/settings.hpp"

namespace {

void printUsage() {
  std::cout << "Usage: email-cleaner [--settings PATH] [--apply]\n"
               "\n"
               "Scans every account in the settings file and reports duplicate emails and old\n"
               "verification-code emails. With --apply, moves them to each account's duplicates\n"
               "folder. Nothing is ever deleted.\n"
               "\n"
               "  --settings PATH  Settings file (default: ~/.config/email-cleaner/settings.json)\n"
               "  --apply          Move messages instead of only reporting them\n"
               "  --help           Show this help\n";
}

}  // namespace

int main(int argumentCount, char* argumentValues[]) {
  std::string settingsPath = "~/.config/email-cleaner/settings.json";
  email_cleaner::CleanupOptions options;

  for (int argumentIndex = 1; argumentIndex < argumentCount; ++argumentIndex) {
    const std::string argument = argumentValues[argumentIndex];
    if (argument == "--apply") {
      options.applyChanges = true;
    } else if (argument == "--settings" && argumentIndex + 1 < argumentCount) {
      settingsPath = argumentValues[++argumentIndex];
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
    email_cleaner::MailboxCleaner cleaner(settings, options, std::cout);
    return cleaner.run();
  } catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << "\n";
    return 1;
  }
}
