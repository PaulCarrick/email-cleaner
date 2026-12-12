#include "email_cleaner/batch_job.hpp"

#include <algorithm>
#include <set>
#include <sstream>
#include <stdexcept>

#include "email_cleaner/duplicate_finder.hpp"
#include "email_cleaner/gemini_content_judge.hpp"
#include "email_cleaner/mailbox_cleaner.hpp"
#include "email_cleaner/time_utilities.hpp"
#include "email_cleaner/verification_code_detector.hpp"

namespace email_cleaner {

namespace {

constexpr std::size_t keptLogLines = 200;

std::filesystem::path processedRangesPath(const Settings& settings) {
  return settings.moveLogPath.parent_path() / "processed-ranges.json";
}

}  // namespace

BatchJob::BatchJob(Settings settings, BatchMode mode, ProviderFactory providerFactory, const HttpClient* httpClient,
                   std::chrono::sys_seconds currentTime)
  : settings(std::move(settings)),
    mode(mode),
    providerFactory(std::move(providerFactory)),
    httpClient(httpClient),
    processedRanges(processedRangesPath(this->settings)),
    windowSize(parseWindowSize(this->settings.batchWindow)),
    currentTime(currentTime),
    runIdentifier(formatIsoTimestamp(currentTime)) {}

void BatchJob::log(const std::string& line) {
  std::lock_guard lock(mutex);
  logLines.push_back(line);
  ++logLineCount;
  while (logLines.size() > keptLogLines) {
    logLines.pop_front();
  }
}

void BatchJob::setState(const std::string& newState) {
  std::lock_guard lock(mutex);
  state = newState;
}

void BatchJob::requestPause() {
  pauseRequested = true;
  std::lock_guard lock(mutex);
  if (state == "running") {
    state = "pausing";
  }
}

void BatchJob::requestMoveFound() {
  moveRequested = true;
}

bool BatchJob::isBusy() const {
  return busy;
}

std::string BatchJob::windowLabel(const DateWindow& window) const {
  return formatImapSearchDate(window.start) + " to " + formatImapSearchDate(window.end - std::chrono::seconds(1));
}

void BatchJob::connect() {
  std::ostringstream connectLog;
  providers = providerFactory(connectLog);
  std::istringstream connectLines(connectLog.str());
  for (std::string line; std::getline(connectLines, line);) {
    log(line);
  }
  std::map<std::string, MailProvider*> providersByAccount;
  for (auto& [accountName, provider] : providers) {
    const std::string address = provider->connect();
    log("Connected to \"" + accountName + "\" (" + address + ")");
    providersByAccount[accountName] = provider.get();

    // Folders are listed once per run. Deleted items and views of mail stored elsewhere are skipped.
    auto excludedFolders = settings.excludedFolders;
    excludedFolders.push_back(provider->deletedItemsFolder().identifier);
    for (const char* virtualFolder : {"\\All", "\\Flagged", "\\Important"}) {
      excludedFolders.push_back(virtualFolder);
    }
    auto& folders = foldersByAccount[accountName];
    for (const auto& folder : provider->listFolders()) {
      if (!MailboxCleaner::isExcludedFolder(folder, excludedFolders)) {
        folders.push_back(folder);
      }
    }

    std::optional<std::chrono::sys_seconds> accountOldest;
    for (const auto& folder : folders) {
      const auto folderOldest = provider->oldestMessageTime(folder);
      if (folderOldest && (!accountOldest || *folderOldest < *accountOldest)) {
        accountOldest = folderOldest;
      }
    }
    std::lock_guard lock(mutex);
    if (accountOldest && (oldestMail == std::chrono::sys_seconds{} || *accountOldest < oldestMail)) {
      oldestMail = *accountOldest;
    }
  }
  if (settings.gemini.enabled && httpClient != nullptr) {
    contentJudge = std::make_unique<GeminiContentJudge>(*httpClient, settings.gemini);
  }
  journal = std::make_unique<MoveJournal>(settings.moveLogPath);
  mover = std::make_unique<MessageMover>(providersByAccount, settings.masterAccount, settings.duplicatesFolderName,
                                         *journal, runIdentifier);
}

std::vector<EmailMessage> BatchJob::scanWindow(const DateWindow& window) {
  std::vector<EmailMessage> messages;
  for (auto& [accountName, provider] : providers) {
    std::set<std::string> seenServerMessageKeys;
    for (const auto& folder : foldersByAccount[accountName]) {
      for (auto& message : provider->listMessagesBetween(folder, window.start, window.end)) {
        // A message with several Gmail labels counts once.
        if (!message.serverMessageKey.empty() && !seenServerMessageKeys.insert(message.serverMessageKey).second) {
          continue;
        }
        messages.push_back(std::move(message));
      }
    }
  }
  return messages;
}

std::string BatchJob::moveEntries(const std::vector<std::size_t>& entryIndexes) {
  std::size_t windowMoved = 0;
  std::size_t windowFailed = 0;
  for (const std::size_t entryIndex : entryIndexes) {
    std::vector<std::size_t> actionIndexes;
    {
      std::lock_guard lock(mutex);
      if (entries[entryIndex].status != "found") {
        continue;
      }
      actionIndexes = entries[entryIndex].actionIndexes;
      entries[entryIndex].status = "moving";
    }
    std::size_t entryMoved = 0;
    for (const std::size_t actionIndex : actionIndexes) {
      const CleanupAction& action = foundActions[actionIndex];
      try {
        mover->moveToDuplicates(action);
        ++entryMoved;
      } catch (const std::exception& moveError) {
        log("FAILED " + action.message.accountName + " | " + action.message.folderPath + " | " +
            action.message.subject + ": " + moveError.what());
      }
    }
    const std::size_t entryFailed = actionIndexes.size() - entryMoved;
    windowMoved += entryMoved;
    windowFailed += entryFailed;
    std::lock_guard lock(mutex);
    movedCount += entryMoved;
    failedCount += entryFailed;
    entries[entryIndex].status = entryFailed == 0 ? "moved" : (entryMoved == 0 ? "failed" : "partlyMoved");
    const auto windowIterator = windowIndexByEntry.find(entryIndex);
    if (entryFailed > 0 && windowIterator != windowIndexByEntry.end()) {
      windowHadFailures[windowIterator->second] = true;
    }
  }
  return std::to_string(windowMoved) + " moved" + (windowFailed > 0 ? ", " + std::to_string(windowFailed) + " failed" : "");
}

void BatchJob::moveFoundLocked() {
  moveRequested = false;
  std::vector<std::size_t> foundEntries;
  {
    std::lock_guard lock(mutex);
    for (std::size_t index = 0; index < entries.size(); ++index) {
      if (entries[index].status == "found") {
        foundEntries.push_back(index);
      }
    }
  }
  if (!foundEntries.empty()) {
    log("Moving " + std::to_string(foundEntries.size()) + " previewed results: " + moveEntries(foundEntries));
  }
  // Every window looked at so far is now done, unless something in it failed or it is still open.
  for (std::size_t windowIndex = 0; windowIndex < scannedWindows.size(); ++windowIndex) {
    const auto& window = scannedWindows[windowIndex];
    if (!windowHadFailures[windowIndex] && !window.contains(currentTime)) {
      processedRanges.add(window);
    }
  }
}

void BatchJob::moveFound() {
  std::lock_guard work(workMutex);
  busy = true;
  setState("moving");
  try {
    if (!mover) {
      connect();
    }
    moveFoundLocked();
    setState("finished");
  } catch (const std::exception& moveError) {
    std::lock_guard lock(mutex);
    state = "failed";
    error = moveError.what();
  }
  busy = false;
}

void BatchJob::run() {
  std::lock_guard work(workMutex);
  busy = true;
  try {
    setState("connecting");
    connect();
    setState(pauseRequested ? "pausing" : "running");

    const DuplicateFinder duplicateFinder(settings.masterAccount, contentJudge.get(), settings.matchThreshold);
    const VerificationCodeDetector verificationDetector(
      settings.verificationPhrases, std::chrono::days(settings.verificationCodeMaximumAgeDays), contentJudge.get());

    DateWindow window = windowContaining(currentTime, windowSize);
    while (true) {
      if (mode == BatchMode::Preview && moveRequested) {
        moveFoundLocked();
      }
      if (pauseRequested) {
        log("Paused. The next run continues from here.");
        setState("paused");
        break;
      }
      std::chrono::sys_seconds oldest;
      {
        std::lock_guard lock(mutex);
        oldest = oldestMail;
      }
      if (oldest == std::chrono::sys_seconds{} || window.end <= oldest) {
        log("Reached the oldest mail.");
        if (mode == BatchMode::Preview && moveRequested) {
          moveFoundLocked();
        }
        setState("finished");
        break;
      }

      const bool isOpenWindow = window.contains(currentTime);
      if (!isOpenWindow && processedRanges.covers(window)) {
        std::lock_guard lock(mutex);
        ++windowsSkipped;
        window = windowBefore(window, windowSize);
        continue;
      }

      {
        std::lock_guard lock(mutex);
        currentWindow = window;
      }
      const auto messages = scanWindow(window);
      const auto actions = MailboxCleaner::mergeActions(
        duplicateFinder.findDuplicates(messages), verificationDetector.findOldVerificationCodes(messages, currentTime));
      auto windowEntries = buildPreviewEntries(actions, messages, settings);

      const std::size_t windowIndex = scannedWindows.size();
      scannedWindows.push_back(window);
      windowHadFailures.push_back(false);
      std::vector<std::size_t> newEntryIndexes;
      {
        std::lock_guard lock(mutex);
        const std::size_t actionOffset = foundActions.size();
        for (auto action : actions) {
          action.message.bodyText.clear();  // Bodies are only needed while matching.
          foundActions.push_back(std::move(action));
        }
        for (auto& previewEntry : windowEntries) {
          Entry entry{previewEntry.kind, std::move(previewEntry.details), windowLabel(window), "found", {}};
          for (const std::size_t actionIndex : previewEntry.actionIndexes) {
            entry.actionIndexes.push_back(actionOffset + actionIndex);
          }
          newEntryIndexes.push_back(entries.size());
          windowIndexByEntry[entries.size()] = windowIndex;
          entries.push_back(std::move(entry));
        }
        ++windowsScanned;
      }

      std::string summary = std::to_string(messages.size()) + " messages, " + std::to_string(actions.size()) + " to move";
      if (mode == BatchMode::Clean) {
        summary += ": " + moveEntries(newEntryIndexes);
        if (!windowHadFailures[windowIndex] && !isOpenWindow) {
          processedRanges.add(window);
        }
      }
      log(windowLabel(window) + ": " + summary);
      window = windowBefore(window, windowSize);
    }
  } catch (const std::exception& runError) {
    log(std::string("Error: ") + runError.what());
    std::lock_guard lock(mutex);
    state = "failed";
    error = runError.what();
  }
  busy = false;
}

nlohmann::json BatchJob::status() const {
  std::lock_guard lock(mutex);
  std::size_t duplicateGroups = 0;
  std::size_t verificationCodes = 0;
  std::size_t waitingToMove = 0;
  for (const auto& entry : entries) {
    (entry.kind == "duplicate" ? duplicateGroups : verificationCodes)++;
    if (entry.status == "found") {
      waitingToMove += entry.actionIndexes.size();
    }
  }
  nlohmann::json logDocument = nlohmann::json::array();
  for (const auto& line : logLines) {
    logDocument.push_back(line);
  }
  return {
    {"state", state},
    {"mode", mode == BatchMode::Preview ? "preview" : "clean"},
    {"runIdentifier", runIdentifier},
    {"error", error},
    {"batchWindow", describeWindowSize(windowSize)},
    {"resultsPerPage", settings.resultsPerPage},
    {"currentWindow",
     currentWindow.end == std::chrono::sys_seconds{} ? nlohmann::json() : nlohmann::json(windowLabel(currentWindow))},
    {"oldestMail", oldestMail == std::chrono::sys_seconds{} ? nlohmann::json() : nlohmann::json(formatIsoTimestamp(oldestMail))},
    {"windowsScanned", windowsScanned},
    {"windowsSkipped", windowsSkipped},
    {"entryCount", entries.size()},
    {"duplicateGroups", duplicateGroups},
    {"verificationCodes", verificationCodes},
    {"waitingToMove", waitingToMove},
    {"movedCount", movedCount},
    {"failedCount", failedCount},
    {"log", logDocument},
    {"logLineCount", logLineCount},
  };
}

nlohmann::json BatchJob::results(std::size_t offset, std::size_t limit) const {
  std::lock_guard lock(mutex);
  nlohmann::json page = nlohmann::json::array();
  for (std::size_t index = offset; index < entries.size() && index < offset + limit; ++index) {
    const auto& entry = entries[index];
    page.push_back({{"index", index},
                    {"kind", entry.kind},
                    {"window", entry.windowLabel},
                    {"status", entry.status},
                    {"details", entry.details}});
  }
  return {{"offset", offset}, {"total", entries.size()}, {"entries", page}};
}

}  // namespace email_cleaner
