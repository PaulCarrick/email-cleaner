#pragma once

#include <string>
#include <vector>

#include "email_cleaner/content_judge.hpp"
#include "email_cleaner/email_message.hpp"

namespace email_cleaner {

// Finds emails whose readable bodies are the same, in any account or folder. Sender, subject and
// date are not compared. Bodies with the same checksum always match. Bodies that only look alike
// are scored, by Gemini when a judge is given and word by word otherwise, and match when the
// score reaches the threshold percentage.
class DuplicateFinder {
public:
  // The judge is optional; without one, look-alike bodies are compared word by word.
  // smartMatchLevel (with a judge): look-alike pairs are compared word by word first; at or above
  // the threshold they match, below smartMatchLevel they do not, and only the rest go to the
  // judge. 0 sends every look-alike pair to the judge.
  DuplicateFinder(std::string masterAccountName, ContentJudge* contentJudge, int matchThreshold = 90,
                  int smartMatchLevel = 0);

  // Returns one action for every message that duplicates a message that is kept.
  // The kept copy is the one in the master account when there is one, otherwise the oldest.
  std::vector<CleanupAction> findDuplicates(const std::vector<EmailMessage>& messages) const;

private:
  bool isPreferredKeeper(const EmailMessage& candidate, const EmailMessage& current) const;

  std::string masterAccountName;
  ContentJudge* contentJudge;
  int matchThreshold;
  int smartMatchLevel;
};

}  // namespace email_cleaner
