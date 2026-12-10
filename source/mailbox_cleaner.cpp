#include "email_cleaner/mailbox_cleaner.hpp"

#include <map>
#include <set>
#include <stdexcept>

#include "email_cleaner/authenticator.hpp"
#include "email_cleaner/duplicate_finder.hpp"
#include "email_cleaner/graph_client.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/text_utilities.hpp"
#include "email_cleaner/time_utilities.hpp"
#include "email_cleaner/verification_code_detector.hpp"

namespace email_cleaner {

namespace {

std::string describeReason(const CleanupAction& action) {
  if (action.reason == CleanupReason::OldVerificationCode) {
    return "old verification code";
  }
  return "duplicate of a message kept in \"" + action.keptMessageAccountName + "\"";
}

}  // namespace

MailboxCleaner::MailboxCleaner(const Settings& settings, CleanupOptions options, std::ostream& output)
  : settings(settings), options(options), output(output) {}

std::vector<CleanupAction> MailboxCleaner::mergeActions(
  const std::vector<CleanupAction>& duplicateActions,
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

int MailboxCleaner::run() {
  HttpClient httpClient;
  // Authenticators must outlive the Graph clients, which call them to refresh expired tokens.
  std::map<std::string, Authenticator> authenticatorsByAccount;
  std::map<std::string, GraphClient> clientsByAccount;
  std::vector<EmailMessage> allMessages;

  std::set<std::string> excludedFolderNames;
  for (const auto& folderName : settings.excludedFolders) {
    excludedFolderNames.insert(toLowerCase(folderName));
  }

  for (const auto& account : settings.accounts) {
    auto [authenticatorIterator, authenticatorInserted] =
      authenticatorsByAccount.emplace(account.name, Authenticator(httpClient, settings, account));
    Authenticator* authenticator = &authenticatorIterator->second;
    auto [iterator, inserted] = clientsByAccount.emplace(
      account.name,
      GraphClient(httpClient, [authenticator] { return authenticator->acquireAccessToken(); }, account.name));
    const GraphClient& client = iterator->second;

    // Guard against a sign-in to the wrong mailbox, which would move mail in the wrong account.
    const auto signedInAddress = client.fetchSignedInAddress();
    if (!account.emailAddress.empty() && toLowerCase(signedInAddress) != toLowerCase(account.emailAddress)) {
      throw std::runtime_error("Account \"" + account.name + "\" is configured as " + account.emailAddress +
                               " but the sign-in is for " + signedInAddress +
                               ". Delete its cached token and sign in again.");
    }

    std::size_t accountMessageCount = 0;
    for (const auto& folder : client.listMailFolders()) {
      if (excludedFolderNames.count(toLowerCase(folder.topLevelName)) != 0) {
        continue;
      }
      auto folderMessages = client.listMessages(folder);
      accountMessageCount += folderMessages.size();
      allMessages.insert(allMessages.end(), folderMessages.begin(), folderMessages.end());
    }
    output << "Scanned " << accountMessageCount << " messages in \"" << account.name << "\" (" << signedInAddress
           << ")\n";
  }

  const DuplicateFinder duplicateFinder(settings.masterAccount,
                                        std::chrono::minutes(settings.duplicateTimeWindowMinutes));
  const VerificationCodeDetector verificationDetector(settings.verificationPhrases,
                                                      std::chrono::days(settings.verificationCodeMaximumAgeDays));
  const auto currentTime = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
  const auto actions = mergeActions(duplicateFinder.findDuplicates(allMessages),
                                    verificationDetector.findOldVerificationCodes(allMessages, currentTime));

  std::size_t duplicateCount = 0;
  std::size_t verificationCount = 0;
  for (const auto& action : actions) {
    (action.reason == CleanupReason::Duplicate ? duplicateCount : verificationCount)++;
    output << (options.applyChanges ? "MOVE  " : "WOULD MOVE  ") << action.message.accountName << " | "
           << action.message.folderName << " | " << formatIsoTimestamp(action.message.receivedTime) << " | "
           << action.message.senderAddress << " | " << action.message.subject << " | " << describeReason(action)
           << "\n";
  }
  output << "\n" << duplicateCount << " duplicates and " << verificationCount
         << " old verification-code emails found.\n";

  if (!options.applyChanges) {
    output << "Dry run: nothing was moved. Run again with --apply to move these messages to \""
           << settings.duplicatesFolderName << "\".\n";
    return 0;
  }

  std::map<std::string, std::string> duplicatesFolderByAccount;
  std::size_t movedCount = 0;
  std::size_t failedCount = 0;
  for (const auto& action : actions) {
    const auto& accountName = action.message.accountName;
    const GraphClient& client = clientsByAccount.at(accountName);
    try {
      auto folderIterator = duplicatesFolderByAccount.find(accountName);
      if (folderIterator == duplicatesFolderByAccount.end()) {
        folderIterator = duplicatesFolderByAccount
                           .emplace(accountName, client.findOrCreateTopLevelFolder(settings.duplicatesFolderName).identifier)
                           .first;
      }
      client.moveMessage(action.message.identifier, folderIterator->second);
      ++movedCount;
    } catch (const std::exception& error) {
      ++failedCount;
      output << "FAILED to move \"" << action.message.subject << "\" in \"" << accountName << "\": " << error.what()
             << "\n";
    }
  }
  output << "Moved " << movedCount << " messages";
  if (failedCount > 0) {
    output << "; " << failedCount << " failed";
  }
  output << ".\n";
  return failedCount == 0 ? 0 : 1;
}

}  // namespace email_cleaner
