#pragma once

#include <ostream>
#include <string>
#include <vector>

#include <map>

#include "email_cleaner/email_message.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/mail_provider.hpp"
#include "email_cleaner/move_journal.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// Scans every configured account and moves duplicates and old verification-code emails into
// the master account's duplicates folder, recording each move so it can be undone.
class MailboxCleaner {
public:
  MailboxCleaner(const Settings& settings, std::ostream& output);

  // Scans and moves everything found.
  int clean();

  // Scans without moving anything, saves what would be moved, and prints it as JSON.
  int preview();

  // Moves what the last preview found, without scanning again.
  int cleanFromPreview();

  // Moves logged messages back where they came from; an empty run identifier means every run.
  int restore(const std::string& runIdentifier);

  // Moves the chosen logged messages back where they came from.
  int restoreRecords(const std::vector<std::string>& recordIdentifiers);

  // Combines duplicate and verification-code actions so that each message appears once.
  static std::vector<CleanupAction> mergeActions(const std::vector<CleanupAction>& duplicateActions,
                                                 const std::vector<CleanupAction>& verificationActions);

  // True when the folder or the top-level folder containing it is in the exclusion list.
  static bool isExcludedFolder(const MailFolder& folder, const std::vector<std::string>& excludedFolders);

private:
  struct ScanResult {
    std::vector<EmailMessage> messages;
    std::vector<CleanupAction> actions;
  };

  ScanResult scan(const HttpClient& httpClient, const std::map<std::string, MailProvider*>& providersByAccount);
  int moveActions(const std::vector<CleanupAction>& actions,
                  const std::map<std::string, MailProvider*>& providersByAccount);

  int restoreMoves(const std::vector<MoveRecord>& pending, MoveJournal& journal);

  const Settings& settings;
  std::ostream& output;
};

}  // namespace email_cleaner
