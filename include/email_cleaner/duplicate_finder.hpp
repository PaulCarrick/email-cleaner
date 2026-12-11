#pragma once

#include <string>
#include <vector>

#include "email_cleaner/content_judge.hpp"
#include "email_cleaner/email_message.hpp"

namespace email_cleaner {

// Finds emails whose readable bodies are the same, in any account or folder. Sender, subject and
// date are not compared.
class DuplicateFinder {
public:
  // The judge is optional; without one only exact content matches count.
  DuplicateFinder(std::string masterAccountName, ContentJudge* contentJudge);

  // Returns one action for every message that duplicates a message that is kept.
  // The kept copy is the one in the master account when there is one, otherwise the oldest.
  std::vector<CleanupAction> findDuplicates(const std::vector<EmailMessage>& messages) const;

private:
  bool isPreferredKeeper(const EmailMessage& candidate, const EmailMessage& current) const;

  std::string masterAccountName;
  ContentJudge* contentJudge;
};

}  // namespace email_cleaner
