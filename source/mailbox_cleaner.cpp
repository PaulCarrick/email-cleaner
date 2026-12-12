#include "email_cleaner/mailbox_cleaner.hpp"

#include <map>
#include <memory>
#include <set>
#include <stdexcept>

#include "email_cleaner/cleanup_preview.hpp"
#include "email_cleaner/duplicate_finder.hpp"
#include "email_cleaner/ignore_list.hpp"
#include "email_cleaner/gemini_content_judge.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/message_mover.hpp"
#include "email_cleaner/move_journal.hpp"
#include "email_cleaner/provider_factory.hpp"
#include "email_cleaner/rule_engine.hpp"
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

MailboxCleaner::ScanResult MailboxCleaner::scan(const HttpClient& httpClient,
                                                const std::map<std::string, MailProvider*>& providersByAccount) {
  std::unique_ptr<ContentJudge> contentJudge;
  if (settings.gemini.enabled) {
    contentJudge = std::make_unique<GeminiContentJudge>(httpClient, settings.gemini);
  }

  ScanResult result;
  for (const auto& account : settings.accounts) {
    MailProvider& provider = *providersByAccount.at(account.name);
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
        if (isProtectedSender(message.senderAddress, settings.protectedSenders)) {
          continue;  // Never cleaned.
        }
        result.messages.push_back(std::move(message));
      }
    }
    output << "Scanned " << accountMessageCount << " messages in \"" << account.name << "\"\n";
  }

  const DuplicateFinder duplicateFinder(settings.masterAccount, contentJudge.get(), settings.matchThreshold,
                                          settings.gemini.smartMatchLevel);
  const VerificationCodeDetector verificationDetector(
    settings.verificationPhrases, std::chrono::days(settings.verificationCodeMaximumAgeDays), contentJudge.get());
  const auto currentTime = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
  // Flagged email can be protected from duplicate and verification-code cleaning; rules see all.
  std::vector<EmailMessage> cleanable;
  for (const auto& message : result.messages) {
    if (!(settings.protectFlaggedEmails && message.isFlagged)) {
      cleanable.push_back(message);
    }
  }
  const IgnoreList ignoreList(ignoreListPath(settings));
  result.actions = giveRulesPriority(
    ignoreList.removeIgnored(RuleEngine(settings.rules, currentTime).apply(result.messages), result.messages),
    ignoreList.removeIgnored(mergeActions(duplicateFinder.findDuplicates(cleanable),
                                          verificationDetector.findOldVerificationCodes(cleanable, currentTime)),
                             result.messages));
  return result;
}

int MailboxCleaner::moveActions(const std::vector<CleanupAction>& actions,
                                const std::map<std::string, MailProvider*>& providersByAccount) {
  if (actions.empty()) {
    output << "Nothing to move.\n";
    return 0;
  }
  const std::string runIdentifier =
    formatIsoTimestamp(std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
  MoveJournal journal(settings.moveLogPath);
  MessageMover mover(providersByAccount, settings.masterAccount, settings.duplicatesFolderName, journal, runIdentifier,
                     settings.duplicatesInMasterAccount);

  std::size_t movedCount = 0;
  std::size_t failedCount = 0;
  for (const auto& action : actions) {
    const auto& message = action.message;
    try {
      mover.moveToDuplicates(action);
      ++movedCount;
      output << "Moved  " << message.accountName << " | " << message.folderPath << " | "
             << formatIsoTimestamp(message.receivedTime) << " | " << message.senderAddress << " | " << message.subject
             << " | "
             << (action.reason == CleanupReason::Rule
                   ? "rule \"" + action.ruleName + "\": " + describeRuleAction(action.ruleAction)
                   : describeCleanupReason(action.reason))
             << "\n";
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

int MailboxCleaner::clean() {
  HttpClient httpClient;
  auto providers = connectProviders(httpClient, settings, output);
  const auto result = scan(httpClient, providers.byAccount);
  return moveActions(result.actions, providers.byAccount);
}

int MailboxCleaner::preview() {
  HttpClient httpClient;
  auto providers = connectProviders(httpClient, settings, output);
  const auto result = scan(httpClient, providers.byAccount);
  savePreviewPlan(previewPlanPath(settings), result.actions);
  // The last line is the preview as JSON, for the settings app.
  output << buildPreview(result.actions, result.messages, settings).dump() << "\n";
  return 0;
}

int MailboxCleaner::cleanFromPreview() {
  const auto actions = loadPreviewPlan(previewPlanPath(settings));
  HttpClient httpClient;
  auto providers = connectProviders(httpClient, settings, output);
  const int status = moveActions(actions, providers.byAccount);
  std::filesystem::remove(previewPlanPath(settings));
  return status;
}

int MailboxCleaner::restore(const std::string& runIdentifier) {
  MoveJournal journal(settings.moveLogPath);
  return restoreMoves(journal.pendingMoves(runIdentifier), journal);
}

int MailboxCleaner::restoreRecords(const std::vector<std::string>& recordIdentifiers) {
  MoveJournal journal(settings.moveLogPath);
  const std::set<std::string> chosen(recordIdentifiers.begin(), recordIdentifiers.end());
  std::vector<MoveRecord> pending;
  for (auto& record : journal.pendingMoves({})) {
    if (chosen.count(record.recordIdentifier) != 0) {
      pending.push_back(std::move(record));
    }
  }
  return restoreMoves(pending, journal);
}

int MailboxCleaner::restoreMoves(const std::vector<MoveRecord>& pending, MoveJournal& journal) {
  if (pending.empty()) {
    output << "Nothing to move back.\n";
    return 0;
  }

  HttpClient httpClient;
  auto providers = connectProviders(httpClient, settings, output);
  MessageMover mover(providers.byAccount, settings.masterAccount, settings.duplicatesFolderName, journal, {},
                     settings.duplicatesInMasterAccount);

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
    if ((restoredCount + failedCount) % 10 == 0) {
      output << "Moved back " << restoredCount << " of " << pending.size() << " so far\n" << std::flush;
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
