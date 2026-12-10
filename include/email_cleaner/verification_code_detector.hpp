#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "email_cleaner/email_message.hpp"

namespace email_cleaner {

class VerificationCodeDetector {
public:
  VerificationCodeDetector(std::vector<std::string> phrases, std::chrono::days maximumAge);

  bool looksLikeVerificationCode(const EmailMessage& message) const;

  std::vector<CleanupAction> findOldVerificationCodes(
    const std::vector<EmailMessage>& messages,
    std::chrono::sys_seconds currentTime) const;

private:
  std::vector<std::string> lowercasePhrases;
  std::chrono::days maximumAge;
};

}  // namespace email_cleaner
