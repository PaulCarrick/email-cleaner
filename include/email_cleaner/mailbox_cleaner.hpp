#pragma once

#include <ostream>
#include <vector>

#include "email_cleaner/email_message.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

struct CleanupOptions {
  bool applyChanges = false;
};

// Runs a full scan of every configured account and moves (or, in dry-run mode, reports)
// duplicates and old verification-code emails into each account's duplicates folder.
class MailboxCleaner {
public:
  MailboxCleaner(const Settings& settings, CleanupOptions options, std::ostream& output);

  int run();

  // Combines duplicate and verification-code actions so that each message appears once.
  static std::vector<CleanupAction> mergeActions(
    const std::vector<CleanupAction>& duplicateActions,
    const std::vector<CleanupAction>& verificationActions);

private:
  const Settings& settings;
  CleanupOptions options;
  std::ostream& output;
};

}  // namespace email_cleaner
