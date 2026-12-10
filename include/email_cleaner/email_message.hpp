#pragma once

#include <chrono>
#include <string>

namespace email_cleaner {

struct EmailMessage {
  std::string identifier;
  std::string accountName;
  std::string folderName;
  std::string internetMessageIdentifier;
  std::string senderAddress;
  std::string subject;
  std::string bodyText;
  std::chrono::sys_seconds receivedTime{};
};

enum class CleanupReason { Duplicate, OldVerificationCode };

struct CleanupAction {
  EmailMessage message;
  CleanupReason reason = CleanupReason::Duplicate;
  // For duplicates: the message that is kept in place of this one.
  std::string keptMessageAccountName;
  std::string keptMessageIdentifier;
};

}  // namespace email_cleaner
