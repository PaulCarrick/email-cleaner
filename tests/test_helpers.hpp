#pragma once

#include <string>

#include "email_cleaner/email_message.hpp"
#include "email_cleaner/time_utilities.hpp"

inline email_cleaner::EmailMessage makeMessage(
  const std::string& identifier,
  const std::string& accountName,
  const std::string& receivedTimestamp,
  const std::string& subject = "Weekly update",
  const std::string& bodyText = "Hello there",
  const std::string& internetMessageIdentifier = "",
  const std::string& senderAddress = "news@example.com") {
  email_cleaner::EmailMessage message;
  message.identifier = identifier;
  message.accountName = accountName;
  message.folderName = "Inbox";
  message.internetMessageIdentifier = internetMessageIdentifier;
  message.senderAddress = senderAddress;
  message.subject = subject;
  message.bodyText = bodyText;
  message.receivedTime = email_cleaner::parseIsoTimestamp(receivedTimestamp);
  return message;
}
