#pragma once

#include <map>
#include <memory>
#include <string>

#include "email_cleaner/mail_provider.hpp"
#include "email_cleaner/move_journal.hpp"

namespace email_cleaner {

// Moves messages into the master account's duplicates folder and puts them back on restore.
// A message already in the master account is moved directly. A message in another account is
// copied into the master and its original is moved to that account's deleted items, because
// mail servers cannot move a message between accounts.
class MessageMover {
public:
  MessageMover(std::map<std::string, MailProvider*> providersByAccount, std::string masterAccountName,
               std::string duplicatesFolderName, MoveJournal& journal, std::string runIdentifier);

  void moveToDuplicates(const CleanupAction& action);

  // Puts one recorded move back. Throws std::runtime_error when the message is no longer there.
  void restore(const MoveRecord& record);

private:
  MailProvider& providerFor(const std::string& accountName) const;
  const MailFolder& duplicatesFolder();

  std::map<std::string, MailProvider*> providersByAccount;
  std::string masterAccountName;
  std::string duplicatesFolderName;
  MoveJournal& journal;
  std::string runIdentifier;
  std::unique_ptr<MailFolder> cachedDuplicatesFolder;
  int moveCounter = 0;
};

}  // namespace email_cleaner
