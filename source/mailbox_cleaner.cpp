#include "email_cleaner/mailbox_cleaner.hpp"

#include <map>
#include <memory>
#include <set>
#include <stdexcept>

#include "email_cleaner/duplicate_finder.hpp"
#include "email_cleaner/gemini_content_judge.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/message_mover.hpp"
#include "email_cleaner/move_journal.hpp"
#include "email_cleaner/provider_factory.hpp"
#include "email_cleaner/text_utilities.hpp"
#include "email_cleaner/time_utilities.hpp"
#include "email_cleaner/verification_code_detector.hpp"

namespace email_cleaner {

namespace {

struct ConnectedProviders {
  std::map<std::string, std::unique_ptr<MailProvider>> owners;
  std::map<std::string, MailProvider*> byAccount;
};

ConnectedProviders connectProviders(const HttpClient& httpClient, const Settings& settings, std::ostream& output) {
  ConnectedProviders providers;
  for (const auto& account : settings.accounts) {
    auto provider = createMailProvider(httpClient, settings, account);
    const std::string address = provider->connect();
    output << "Connected to \"" << account.name << "\" (" << address << ")\n";
    providers.byAccount[account.name] = provider.get();
    providers.owners[account.name] = std::move(provider);
  }
  return providers;
}

}  // namespace

MailboxCleaner::MailboxCleaner(const Settings& settings, std::ostream& output) : settings(settings), output(output) {}

bool MailboxCleaner::isExcludedFolder(const MailFolder& folder, const std::vector<std::string>& excludedFolders) {
  for (const auto& excluded : excludedFolders) {
    const std::string lowerExcluded = toLowerCase(excluded);
    if (lowerExcluded == toLowerCase(folder.topLevelName) || lowerExcluded == toLowerCase(folder.displayPath) ||
        lowerExcluded == toLowerCase(folder.identifier) ||
        (!folder.specialUse.empty() && lowerExcluded == toLowerCase(folder.specialUse))) {
      return true;
    }
  }
  return false;
}

std::vector<CleanupAction> MailboxCleaner::mergeActions(const std::vector<CleanupAction>& duplicateActions,
                                                        const std::vector<CleanupAction>& verificationActions) {
  std::vector<CleanupAction> merged;
  std::set<std::pair<std::string, std::string>> seenMessages;
  for (const auto* actions : {&duplicateActions, &verificationActions}) {
    for (const auto& action : *actions) {
      if (seenMessages.emplace(action.message.accountName, action.message.identifier).second) {
        merged.push_back(action);
      }
    }
  }
  return merged;
}

int MailboxCleaner::clean() {
  HttpClient httpClient;
  std::unique_ptr<ContentJudge> contentJudge;
  if (settings.gemini.enabled) {
    contentJudge = std::make_unique<GeminiContentJudge>(httpClient, settings.gemini);
  }
  auto providers = connectProviders(httpClient, settings, output);

  std::vector<EmailMessage> allMessages;
  for (const auto& account : settings.accounts) {
    MailProvider& provider = *providers.byAccount.at(account.name);
    // Always skipped: deleted items, where originals moved out of other accounts are parked, and
    // views that show messages stored elsewhere (Gmail's All Mail, Starred and Important).
    auto excludedFolders = settings.excludedFolders;
    excludedFolders.push_back(provider.deletedItemsFolder().identifier);
    for (const char* virtualFolder : {"\\All", "\\Flagged", "\\Important"}) {
      excludedFolders.push_back(virtualFolder);
    }

    std::size_t accountMessageCount = 0;
    std::set<std::string> seenServerMessageKeys;
    for (const auto& folder : provider.listFolders()) {
      if (isExcludedFolder(folder, excludedFolders)) {
        continue;
      }
      for (auto& message : provider.listMessages(folder)) {
        // A message with several Gmail labels is listed once, from the first folder that has it.
        if (!message.serverMessageKey.empty() && !seenServerMessageKeys.insert(message.serverMessageKey).second) {
          continue;
        }
        ++accountMessageCount;
        allMessages.push_back(std::move(message));
      }
    }
    output << "Scanned " << accountMessageCount << " messages in \"" << account.name << "\"\n";
  }

  const DuplicateFinder duplicateFinder(settings.masterAccount, contentJudge.get());
  const VerificationCodeDetector verificationDetector(
    settings.verificationPhrases, std::chrono::days(settings.verificationCodeMaximumAgeDays), contentJudge.get());
  const auto currentTime = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
  const auto actions = mergeActions(duplicateFinder.findDuplicates(allMessages),
                                    verificationDetector.findOldVerificationCodes(allMessages, currentTime));
  if (actions.empty()) {
    output << "Nothing to move.\n";
    return 0;
  }

  const std::string runIdentifier = formatIsoTimestamp(currentTime);
  MoveJournal journal(settings.moveLogPath);
  MessageMover mover(providers.byAccount, settings.masterAccount, settings.duplicatesFolderName, journal,
                     runIdentifier);

  std::size_t movedCount = 0;
  std::size_t failedCount = 0;
  for (const auto& action : actions) {
    const auto& message = action.message;
    try {
      mover.moveToDuplicates(action);
      ++movedCount;
      output << "Moved  " << message.accountName << " | " << message.folderPath << " | "
             << formatIsoTimestamp(message.receivedTime) << " | " << message.senderAddress << " | " << message.subject
             << " | " << describeCleanupReason(action.reason) << "\n";
    } catch (const std::exception& error) {
      ++failedCount;
      output << "FAILED " << message.accountName << " | " << message.folderPath << " | " << message.subject << ": "
             << error.what() << "\n";
    }
  }
  output << "\nMoved " << movedCount << " messages to \"" << settings.duplicatesFolderName << "\" in \""
         << settings.masterAccount << "\"";
  if (failedCount > 0) {
    output << "; " << failedCount << " failed";
  }
  output << ".\nRun identifier: " << runIdentifier << " (undo with: email-cleaner restore --run " << runIdentifier
         << ")\n";
  return failedCount == 0 ? 0 : 1;
}

int MailboxCleaner::restore(const std::string& runIdentifier) {
  MoveJournal journal(settings.moveLogPath);
  const auto pending = journal.pendingMoves(runIdentifier);
  if (pending.empty()) {
    output << "Nothing to restore.\n";
    return 0;
  }

  HttpClient httpClient;
  auto providers = connectProviders(httpClient, settings, output);
  MessageMover mover(providers.byAccount, settings.masterAccount, settings.duplicatesFolderName, journal, {});

  std::size_t restoredCount = 0;
  std::size_t failedCount = 0;
  for (const auto& record : pending) {
    try {
      mover.restore(record);
      ++restoredCount;
      output << "Restored " << record.sourceAccount << " | " << record.sourceFolderPath << " | " << record.subject
             << "\n";
    } catch (const std::exception& error) {
      ++failedCount;
      output << "SKIPPED  " << record.sourceAccount << " | " << record.sourceFolderPath << " | " << record.subject
             << ": " << error.what() << "\n";
    }
  }
  output << "\nRestored " << restoredCount << " messages";
  if (failedCount > 0) {
    output << "; " << failedCount << " could not be restored";
  }
  output << ".\n";
  return failedCount == 0 ? 0 : 1;
}

}  // namespace email_cleaner
