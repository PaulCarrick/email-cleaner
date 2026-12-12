#pragma once

#include <utility>
#include <vector>

#include "email_cleaner/email_message.hpp"

namespace email_cleaner {

// Second opinion on questions that plain text comparison cannot settle, such as whether two
// emails that differ only in tracking links are the same email. Gemini is one implementation.
class ContentJudge {
public:
  virtual ~ContentJudge() = default;

  // For each pair of indexes into messages, returns how much of the two bodies is the same, as a
  // percentage from 0 to 100. Only the bodies are compared.
  virtual std::vector<int> scoreSimilarity(const std::vector<EmailMessage>& messages,
                                           const std::vector<std::pair<std::size_t, std::size_t>>& pairs) = 0;

  // Returns true when the message is a one-time verification, sign-in or security code.
  virtual bool isVerificationCode(const EmailMessage& message) = 0;
};

}  // namespace email_cleaner
