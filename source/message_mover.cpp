#include "email_cleaner/message_mover.hpp"

#include <stdexcept>
#include <utility>

#include "email_cleaner/rule_engine.hpp"
#include "email_cleaner/text_utilities.hpp"
#include "email_cleaner/time_utilities.hpp"

namespace email_cleaner {

std::string describeCleanupReason(CleanupReason reason) {
  switch (reason) {
    case CleanupReason::Duplicate: return "duplicate";
    case CleanupReason::OldVerificationCode: return "old verification code";
    case CleanupReason::Rule: return "rule";
  }
  return "duplicate";
}

MessageMover::MessageMover(std::map<std::string, MailProvider*> providersByAccount, std::string masterAccountName,
                           std::string duplicatesFolderName, MoveJournal& journal, std::string runIdentifier,
                           bool duplicatesInMaster)
  : providersByAccount(std::move(providersByAccount)),
    masterAccountName(std::move(masterAccountName)),
    duplicatesFolderName(std::move(duplicatesFolderName)),
    journal(journal),
    runIdentifier(std::move(runIdentifier)),
    duplicatesInMaster(duplicatesInMaster) {}

MailProvider& MessageMover::providerFor(const std::string& accountName) const {
  const auto iterator = providersByAccount.find(accountName);
  if (iterator == providersByAccount.end() || iterator->second == nullptr) {
    throw std::runtime_error("Account \"" + accountName + "\" is not configured");
  }
  return *iterator->second;
}

const MailFolder& MessageMover::duplicatesFolder(const std::string& accountName) {
  const auto cached = duplicatesFolderByAccount.find(accountName);
  if (cached != duplicatesFolderByAccount.end()) {
    return cached->second;
  }
  // An existing folder at any depth (such as "Cleanup/Duplicates") is used as it is; a name
  // without a "/" that does not exist yet is created at the top level.
  MailProvider& provider = providerFor(accountName);
  for (const auto& folder : provider.listFolders()) {
    if (toLowerCase(folder.displayPath) == toLowerCase(duplicatesFolderName)) {
      return duplicatesFolderByAccount.emplace(accountName, folder).first->second;
    }
  }
  if (duplicatesFolderName.find('/') != std::string::npos) {
    throw std::runtime_error("The duplicates folder \"" + duplicatesFolderName + "\" does not exist in \"" +
                             accountName + "\". Create it in your mail app or choose another folder.");
  }
  return duplicatesFolderByAccount.emplace(accountName, provider.ensureTopLevelFolder(duplicatesFolderName))
    .first->second;
}

void MessageMover::applyRule(const CleanupAction& action) {
  const EmailMessage& message = action.message;
  MailProvider& provider = providerFor(message.accountName);
  MailFolder destination;
  switch (action.ruleAction) {
    case RuleActionType::Delete: destination = provider.deletedItemsFolder(); break;
    case RuleActionType::Archive: destination = provider.archiveFolder(); break;
    case RuleActionType::Junk: destination = provider.junkFolder(); break;
    case RuleActionType::Move: {
      bool found = false;
      for (const auto& folder : provider.listFolders()) {
        if (toLowerCase(folder.displayPath) == toLowerCase(action.ruleFolder)) {
          destination = folder;
          found = true;
        }
      }
      if (!found) {
        if (action.ruleFolder.find('/') != std::string::npos) {
          throw std::runtime_error("Folder \"" + action.ruleFolder + "\" does not exist in " + message.accountName);
        }
        destination = provider.ensureTopLevelFolder(action.ruleFolder);
      }
      break;
    }
  }
  if (destination.identifier == message.folderIdentifier) {
    return;  // Already there.
  }

  MoveRecord record;
  record.recordIdentifier = runIdentifier + "-" + std::to_string(++moveCounter);
  record.runIdentifier = runIdentifier;
  record.movedAt = formatIsoTimestamp(std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  record.reason = "rule \"" + action.ruleName + "\": " + describeRuleAction(action.ruleAction);
  record.internetMessageIdentifier = message.internetMessageIdentifier;
  record.subject = message.subject;
  record.senderAddress = message.senderAddress;
  record.receivedAt = formatIsoTimestamp(message.receivedTime);
  record.sourceAccount = message.accountName;
  record.sourceFolderIdentifier = message.folderIdentifier;
  record.sourceFolderPath = message.folderPath;
  record.sourceMessageIdentifier = message.identifier;
  record.destinationAccount = message.accountName;
  record.destinationFolderIdentifier = destination.identifier;
  record.destinationMessageIdentifier = provider.moveMessage(message.identifier, destination);
  journal.recordMove(record);
}

void MessageMover::moveToDuplicates(const CleanupAction& action) {
  if (action.reason == CleanupReason::Rule) {
    applyRule(action);
    return;
  }
  const EmailMessage& message = action.message;
  // Each account keeps its own duplicates when the folder is not in the master account.
  const std::string destinationAccount = duplicatesInMaster ? masterAccountName : message.accountName;
  MailProvider& master = providerFor(destinationAccount);
  const MailFolder& destination = duplicatesFolder(destinationAccount);

  MoveRecord record;
  record.recordIdentifier = runIdentifier + "-" + std::to_string(++moveCounter);
  record.runIdentifier = runIdentifier;
  record.movedAt = formatIsoTimestamp(std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  record.reason = describeCleanupReason(action.reason);
  record.internetMessageIdentifier = message.internetMessageIdentifier;
  record.subject = message.subject;
  record.senderAddress = message.senderAddress;
  record.receivedAt = formatIsoTimestamp(message.receivedTime);
  record.sourceAccount = message.accountName;
  record.sourceFolderIdentifier = message.folderIdentifier;
  record.sourceFolderPath = message.folderPath;
  record.sourceMessageIdentifier = message.identifier;
  record.destinationAccount = destinationAccount;
  record.destinationFolderIdentifier = destination.identifier;

  if (message.accountName == destinationAccount) {
    record.destinationMessageIdentifier = master.moveMessage(message.identifier, destination);
    journal.recordMove(record);
    return;
  }

  // Between accounts: copy into the master, then park the original in its own deleted items.
  MailProvider& source = providerFor(message.accountName);
  const std::string rawMessage = source.exportRawMessage(message.identifier);
  record.destinationMessageIdentifier =
    master.importRawMessage(destination, rawMessage, message.isRead, message.receivedTime);
  try {
    const MailFolder parkingFolder = source.deletedItemsFolder();
    record.originalParkedFolderIdentifier = parkingFolder.identifier;
    record.originalParkedMessageIdentifier = source.moveMessage(message.identifier, parkingFolder);
  } catch (...) {
    // The copy exists in the master, so record it even though the original stayed put.
    record.originalParkedFolderIdentifier.clear();
    journal.recordMove(record);
    throw;
  }
  journal.recordMove(record);
}

void MessageMover::restore(const MoveRecord& record) {
  MailProvider& source = providerFor(record.sourceAccount);
  const auto sourceFolder = source.findFolder(record.sourceFolderIdentifier);
  if (!sourceFolder) {
    throw std::runtime_error("Original folder \"" + record.sourceFolderPath + "\" no longer exists in \"" +
                             record.sourceAccount + "\"");
  }

  if (record.sourceAccount == record.destinationAccount) {
    if (!source.findMessage(record.destinationMessageIdentifier, record.destinationFolderIdentifier)) {
      throw std::runtime_error("Message is no longer in \"" + record.destinationFolderIdentifier + "\"");
    }
    source.moveMessage(record.destinationMessageIdentifier, *sourceFolder);
    journal.recordRestore(record.recordIdentifier);
    return;
  }

  MailProvider& master = providerFor(record.destinationAccount);
  if (!record.originalParkedFolderIdentifier.empty()) {
    if (!source.findMessage(record.originalParkedMessageIdentifier, record.originalParkedFolderIdentifier)) {
      throw std::runtime_error("Original is no longer in \"" + record.originalParkedFolderIdentifier + "\" of \"" +
                               record.sourceAccount + "\"");
    }
    source.moveMessage(record.originalParkedMessageIdentifier, *sourceFolder);
  }
  // The original is back, so the copy in the master goes to the master's deleted items.
  if (master.findMessage(record.destinationMessageIdentifier, record.destinationFolderIdentifier)) {
    master.moveMessage(record.destinationMessageIdentifier, master.deletedItemsFolder());
  }
  journal.recordRestore(record.recordIdentifier);
}

}  // namespace email_cleaner
