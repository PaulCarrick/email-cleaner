#include "email_cleaner/verification_code_detector.hpp"

#include <utility>

#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

VerificationCodeDetector::VerificationCodeDetector(std::vector<std::string> phrases, std::chrono::days maximumAge)
  : maximumAge(maximumAge) {
  for (const auto& phrase : phrases) {
    const std::string normalizedPhrase = normalizeWhitespace(phrase);
    if (!normalizedPhrase.empty()) {
      lowercasePhrases.push_back(normalizedPhrase);
    }
  }
}

bool VerificationCodeDetector::looksLikeVerificationCode(const EmailMessage& message) const {
  const std::string searchableText = normalizeWhitespace(message.subject) + '\n' + normalizeWhitespace(message.bodyText);
  for (const auto& phrase : lowercasePhrases) {
    if (searchableText.find(phrase) != std::string::npos) {
      return true;
    }
  }
  return false;
}

std::vector<CleanupAction> VerificationCodeDetector::findOldVerificationCodes(
  const std::vector<EmailMessage>& messages,
  std::chrono::sys_seconds currentTime) const {
  std::vector<CleanupAction> actions;
  for (const auto& message : messages) {
    if (currentTime - message.receivedTime > maximumAge && looksLikeVerificationCode(message)) {
      actions.push_back(CleanupAction{message, CleanupReason::OldVerificationCode, {}, {}});
    }
  }
  return actions;
}

}  // namespace email_cleaner
