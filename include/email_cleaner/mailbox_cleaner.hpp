#pragma once

#include <ostream>
#include <string>
#include <vector>

#include "email_cleaner/email_message.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// Scans every configured account and moves duplicates and old verification-code emails into
// the master account's duplicates folder, recording each move so it can be undone.
class MailboxCleaner {
public:
  MailboxCleaner(const Settings& settings, std::ostream& output);

  int clean();

  // Moves logged messages back where they came from; an empty run identifier means every run.
  int restore(const std::string& runIdentifier);

  // Combines duplicate and verification-code actions so that each message appears once.
  static std::vector<CleanupAction> mergeActions(const std::vector<CleanupAction>& duplicateActions,
                                                 const std::vector<CleanupAction>& verificationActions);

  // True when the folder or the top-level folder containing it is in the exclusion list.
  static bool isExcludedFolder(const MailFolder& folder, const std::vector<std::string>& excludedFolders);

private:
  const Settings& settings;
  std::ostream& output;
};

}  // namespace email_cleaner
