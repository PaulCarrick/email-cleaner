#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "email_cleaner/content_judge.hpp"
#include "email_cleaner/email_message.hpp"

namespace email_cleaner {

// Finds old verification-code emails. A message must contain one of the phrases; when a judge
// is given, the judge must also agree that it is a verification code.
class VerificationCodeDetector {
public:
  VerificationCodeDetector(std::vector<std::string> phrases, std::chrono::days maximumAge, ContentJudge* contentJudge);

  bool containsVerificationPhrase(const EmailMessage& message) const;

  std::vector<CleanupAction> findOldVerificationCodes(const std::vector<EmailMessage>& messages,
                                                      std::chrono::sys_seconds currentTime) const;

private:
  std::vector<std::string> normalizedPhrases;
  std::chrono::days maximumAge;
  ContentJudge* contentJudge;
};

}  // namespace email_cleaner
