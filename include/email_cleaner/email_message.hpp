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
  std::string senderName;
  // The To and Cc lines, decoded, as written in the headers.
  std::string recipients;
  std::string subject;
  std::string bodyText;
  std::chrono::sys_seconds receivedTime{};
  bool isRead = false;
  // Flagged for follow-up (Outlook), starred (Gmail) or flagged (Apple Mail): the IMAP \Flagged flag.
  bool isFlagged = false;
  bool hasAttachments = false;
  // Set when the server shows one message in several folders (Gmail labels): every copy with
  // the same key in an account is the same stored message, not a duplicate.
  std::string serverMessageKey;
};

enum class CleanupReason { Duplicate, OldVerificationCode, Rule };

// What a rule does with an email. Delete, Archive and Junk move it to that account's Deleted
// Items, Archive (All Mail in Gmail) or Junk folder; Move moves it to a folder in the same account.
enum class RuleActionType { Move, Delete, Archive, Junk };

std::string describeCleanupReason(CleanupReason reason);

struct CleanupAction {
  EmailMessage message;
  CleanupReason reason = CleanupReason::Duplicate;
  // For duplicates: the message that is kept in place of this one.
  std::string keptMessageAccountName;
  std::string keptMessageIdentifier;
  std::string keptMessageFolderIdentifier;
  // For duplicates: how much of this body matches the kept copy's, from 0 to 100.
  int matchPercent = 100;
  // For rules: which rule matched, its action, and for Move the destination folder path.
  std::string ruleName;
  RuleActionType ruleAction = RuleActionType::Move;
  std::string ruleFolder;
};

}  // namespace email_cleaner
