#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "email_cleaner/email_message.hpp"

namespace email_cleaner {

class DuplicateFinder {
public:
  DuplicateFinder(std::string masterAccountName, std::chrono::minutes timeWindow);

  // Returns one action for every message that duplicates a message that is kept.
  // The kept copy is the one in the master account when there is one, otherwise the oldest.
  std::vector<CleanupAction> findDuplicates(const std::vector<EmailMessage>& messages) const;

private:
  bool isPreferredKeeper(const EmailMessage& candidate, const EmailMessage& current) const;

  std::string masterAccountName;
  std::chrono::minutes timeWindow;
};

}  // namespace email_cleaner
