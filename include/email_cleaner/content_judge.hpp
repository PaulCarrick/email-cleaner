#pragma once

#include <vector>

#include "email_cleaner/email_message.hpp"

namespace email_cleaner {

// Second opinion on questions that plain text comparison cannot settle, such as whether two
// emails that differ only in tracking links are the same email. Gemini is one implementation.
class ContentJudge {
public:
  virtual ~ContentJudge() = default;

  // Given messages whose bodies look alike but are not identical, returns groups of indexes into
  // the list whose bodies are the same. Only the bodies are compared. Each group has two or more
  // indexes.
  virtual std::vector<std::vector<std::size_t>> groupSameContent(const std::vector<EmailMessage>& messages) = 0;

  // Returns true when the message is a one-time verification, sign-in or security code.
  virtual bool isVerificationCode(const EmailMessage& message) = 0;
};

}  // namespace email_cleaner
