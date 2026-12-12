#include "email_cleaner/verification_code_detector.hpp"

#include <utility>

#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

VerificationCodeDetector::VerificationCodeDetector(std::vector<std::string> phrases, std::chrono::days maximumAge,
                                                   ContentJudge* contentJudge)
  : maximumAge(maximumAge), contentJudge(contentJudge) {
  for (const auto& phrase : phrases) {
    const std::string normalizedPhrase = normalizeWhitespace(phrase);
    if (!normalizedPhrase.empty()) {
      normalizedPhrases.push_back(normalizedPhrase);
    }
  }
}

bool VerificationCodeDetector::containsVerificationPhrase(const EmailMessage& message) const {
  const std::string searchableText = normalizeWhitespace(message.subject) + '\n' + normalizeWhitespace(message.bodyText);
  for (const auto& phrase : normalizedPhrases) {
    if (searchableText.find(phrase) != std::string::npos) {
      return true;
    }
  }
  return false;
}

std::vector<CleanupAction> VerificationCodeDetector::findOldVerificationCodes(
  const std::vector<EmailMessage>& messages, std::chrono::sys_seconds currentTime) const {
  std::vector<CleanupAction> actions;
  for (const auto& message : messages) {
    if (currentTime - message.receivedTime <= maximumAge || !containsVerificationPhrase(message)) {
      continue;
    }
    if (contentJudge != nullptr && !contentJudge->isVerificationCode(message)) {
      continue;
    }
    CleanupAction action;
    action.message = message;
    action.reason = CleanupReason::OldVerificationCode;
    actions.push_back(std::move(action));
  }
  return actions;
}

}  // namespace email_cleaner
