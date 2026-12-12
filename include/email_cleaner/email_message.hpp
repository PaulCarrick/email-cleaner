#pragma once

#include <chrono>
#include <string>

namespace email_cleaner {

struct MailFolder {
  std::string identifier;
  // Full path such as "Inbox/Receipts".
  std::string displayPath;
  // Name of the top-level folder this folder lives under.
  std::string topLevelName;
  // Special-use attribute such as \Trash, \Junk or \Sent, when the server reports one.
  std::string specialUse;
};

struct EmailMessage {
  std::string identifier;
  std::string accountName;
  std::string folderIdentifier;
  std::string folderPath;
  std::string internetMessageIdentifier;
  std::string senderAddress;
  std::string subject;
  std::string bodyText;
  std::chrono::sys_seconds receivedTime{};
  bool isRead = false;
  // Set when the server shows one message in several folders (Gmail labels): every copy with
  // the same key in an account is the same stored message, not a duplicate.
  std::string serverMessageKey;
};

enum class CleanupReason { Duplicate, OldVerificationCode };

std::string describeCleanupReason(CleanupReason reason);

struct CleanupAction {
  EmailMessage message;
  CleanupReason reason = CleanupReason::Duplicate;
  // For duplicates: the message that is kept in place of this one.
  std::string keptMessageAccountName;
  std::string keptMessageIdentifier;
  // For duplicates: how much of this body matches the kept copy's, from 0 to 100.
  int matchPercent = 100;
};

}  // namespace email_cleaner
