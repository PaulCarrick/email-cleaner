#include "email_cleaner/batch_job.hpp"

#include <algorithm>
#include <ctime>
#include <set>
#include <sstream>
#include <stdexcept>

#include "email_cleaner/duplicate_finder.hpp"
#include "email_cleaner/gemini_content_judge.hpp"
#include "email_cleaner/mailbox_cleaner.hpp"
#include "email_cleaner/platform.hpp"
#include "email_cleaner/rule_engine.hpp"
#include "email_cleaner/time_utilities.hpp"
#include "email_cleaner/verification_code_detector.hpp"

namespace email_cleaner {

namespace {

// Enough lines to follow a run with a line every ten messages.
constexpr std::size_t keptLogLines = 500;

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
    ignoreList(ignoreListPath(this->settings)),
    windowSize(parseWindowSize(this->settings.batchWindow)),
    currentTime(currentTime),
    runIdentifier(formatIsoTimestamp(currentTime)) {}

void BatchJob::limitToPeriod(const std::string& period) {
  // Periods follow the local calendar: "day" is today since midnight, "week" is today and the six
  // days before it, and "month" starts on the same date last month.
  const DateWindow today = windowContaining(currentTime, WindowSize::Day);
  periodName = period;
  if (period == "day") {
    periodStart = today.start;
  } else if (period == "week") {
    periodStart = windowContaining(today.start - std::chrono::days(6), WindowSize::Day).start;
  } else if (period == "month") {
    const std::time_t now = static_cast<std::time_t>(today.start.time_since_epoch().count());
    std::tm local = toLocalTime(now);
    local.tm_mon -= 1;
    local.tm_isdst = -1;
    periodStart = std::chrono::sys_seconds{std::chrono::seconds{std::mktime(&local)}};
  } else {
    periodName = "all";
    periodStart.reset();
  }
}

void BatchJob::log(const std::string& line) {
  std::lock_guard lock(mutex);
  logLines.push_back(line);
  ++logLineCount;
  while (logLines.size() > keptLogLines) {
    logLines.pop_front();
  }
}

void BatchJob::setPhase(const std::string& phase) {
  std::lock_guard lock(mutex);
  progress.phase = phase;
}

std::string BatchJob::accountAddress(const std::string& accountName) const {
  for (const auto& account : settings.accounts) {
    if (account.name == accountName) {
      return account.emailAddress;
    }
  }
  return accountName;
}

// Counts and logs each request to the judge, so the app can show Gemini's part of the work.
class CountingJudge : public ContentJudge {
public:
  CountingJudge(ContentJudge& judge, int matchThreshold, std::function<void(const std::string&)> report)
    : judge(judge), matchThreshold(matchThreshold), report(std::move(report)) {}

  std::vector<int> scoreSimilarity(const std::vector<EmailMessage>& messages,
                                   const std::vector<std::pair<std::size_t, std::size_t>>& pairs) override {
    report("Asking Gemini to score " + std::to_string(pairs.size()) + " look-alike " +
           (pairs.size() == 1 ? "pair" : "pairs") + " (" + std::to_string(messages.size()) + " bodies)");
    auto scores = judge.scoreSimilarity(messages, pairs);
    std::size_t matching = 0;
    for (const int score : scores) {
      matching += score >= matchThreshold ? 1 : 0;
    }
    std::string detail;
    for (std::size_t index = 0; index < scores.size() && index < 8; ++index) {
      detail += (index == 0 ? "" : ", ") + std::to_string(scores[index]) + "%";
    }
    report("Gemini scores: " + detail + (scores.size() > 8 ? ", …" : "") + " (" + std::to_string(matching) + " at or above " +
           std::to_string(matchThreshold) + "%)");
    return scores;
  }

  bool isVerificationCode(const EmailMessage& message) override {
    const bool answer = judge.isVerificationCode(message);
    report("Asked Gemini whether \"" + message.subject + "\" is a verification code: " + (answer ? "yes" : "no"));
    return answer;
  }

private:
  ContentJudge& judge;
  int matchThreshold;
  std::function<void(const std::string&)> report;
};

void BatchJob::setState(const std::string& newState) {
  std::lock_guard lock(mutex);
  state = newState;
  if (newState == "finished" || newState == "paused" || newState == "failed") {
    progress.phase.clear();
    stoppedAt = std::chrono::steady_clock::now();
  }
}

bool BatchJob::setIgnored(std::size_t entryIndex, bool ignored) {
  std::lock_guard lock(mutex);
  if (entryIndex >= entries.size()) {
    return false;
  }
  Entry& entry = entries[entryIndex];
  if (entry.status != (ignored ? "found" : "ignored")) {
    return entry.status == (ignored ? "ignored" : "found");  // Already as asked.
  }
  if (ignored) {
    ignoreList.ignore(entry.kind, entry.messageKeys);
    entry.status = "ignored";
  } else {
    ignoreList.stopIgnoring(entry.kind, entry.messageKeys);
    entry.status = "found";
  }
  return true;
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
  setPhase("connecting");
  for (auto& [accountName, provider] : providers) {
    {
      std::lock_guard lock(mutex);
      progress.account = accountAddress(accountName);
      progress.folder.clear();
    }
    log("Connecting to " + accountAddress(accountName) + "…");
    const std::string address = provider->connect();
    log("Connected to \"" + accountName + "\" (" + address + ")");
    providersByAccount[accountName] = provider.get();

    // Every tenth message read is logged, with the running counts shown in the app.
    provider->setProgressListener([this, accountName](const EmailMessage& message, std::size_t done, std::size_t total) {
      std::string line;
      {
        std::lock_guard lock(mutex);
        progress.folderDone = done;
        progress.folderTotal = total;
        ++progress.windowMessages;
        ++progress.totalMessages;
        progress.lastSubject = message.subject;
        progress.lastSender = message.senderAddress;
        progress.lastReceived = formatIsoTimestamp(message.receivedTime);
        if (done % 10 == 0 || done == total) {
          line = progress.account + " › " + progress.folder + ": " + std::to_string(done) + " of " +
                 std::to_string(total) + " · \"" + message.subject.substr(0, 80) + "\" from " + message.senderAddress +
                 " · " + progress.lastReceived;
        }
      }
      if (!line.empty()) {
        log(line);
      }
    });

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
    log(accountAddress(accountName) + ": " + std::to_string(folders.size()) + " folders to scan; finding the oldest message…");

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
  ContentJudge* baseJudge = injectedJudge.get();
  if (baseJudge == nullptr && settings.gemini.enabled && httpClient != nullptr) {
    geminiJudge = std::make_unique<GeminiContentJudge>(*httpClient, settings.gemini);
    baseJudge = geminiJudge.get();
  }
  if (baseJudge != nullptr) {
    contentJudge = std::make_unique<CountingJudge>(*baseJudge, settings.matchThreshold, [this](const std::string& line) {
      {
        std::lock_guard lock(mutex);
        if (line.rfind("Asking", 0) == 0 || line.rfind("Asked", 0) == 0) {
          ++progress.geminiRequests;
        }
      }
      log(line);
    });
  }
  std::string oldestText;
  {
    std::lock_guard lock(mutex);
    oldestText = oldestMail == std::chrono::sys_seconds{} ? std::string("none") : formatIsoTimestamp(oldestMail);
  }
  log("Oldest mail: " + oldestText + ". Working back from today one " + describeWindowSize(windowSize) + " at a time.");
  journal = std::make_unique<MoveJournal>(settings.moveLogPath);
  mover = std::make_unique<MessageMover>(providersByAccount, settings.masterAccount, settings.duplicatesFolderName,
                                         *journal, runIdentifier, settings.duplicatesInMasterAccount);
}

std::vector<EmailMessage> BatchJob::scanWindow(const DateWindow& window) {
  std::vector<EmailMessage> messages;
  setPhase("scanning");
  {
    std::lock_guard lock(mutex);
    progress.windowMessages = 0;
  }
  log("Scanning " + windowLabel(window) + "…");
  for (auto& [accountName, provider] : providers) {
    std::set<std::string> seenServerMessageKeys;
    for (const auto& folder : foldersByAccount[accountName]) {
      {
        std::lock_guard lock(mutex);
        progress.account = accountAddress(accountName);
        progress.folder = folder.displayPath;
        progress.folderDone = 0;
        progress.folderTotal = 0;
      }
      for (auto& message : provider->listMessagesBetween(folder, window.start, window.end)) {
        // A message with several Gmail labels counts once.
        if (!message.serverMessageKey.empty() && !seenServerMessageKeys.insert(message.serverMessageKey).second) {
          continue;
        }
        // Email from protected senders is never cleaned, and never counts as a kept copy.
        if (isProtectedSender(message.senderAddress, settings.protectedSenders)) {
          continue;
        }
        messages.push_back(std::move(message));
      }
    }
  }
  return messages;
}

bool BatchJob::isStillThere(const std::string& accountName, const std::string& messageIdentifier,
                            const std::string& folderIdentifier) {
  const auto provider = providers.find(accountName);
  if (provider == providers.end() || messageIdentifier.empty() || folderIdentifier.empty()) {
    return false;
  }
  return provider->second->findMessage(messageIdentifier, folderIdentifier).has_value();
}

std::string BatchJob::moveEntries(const std::vector<std::size_t>& entryIndexes, bool checkStillThere) {
  std::size_t windowMoved = 0;
  std::size_t windowFailed = 0;
  std::size_t windowSkipped = 0;
  {
    std::lock_guard lock(mutex);
    progress.phase = "moving";
    progress.moveDone = 0;
    progress.moveTotal = 0;
    for (const std::size_t entryIndex : entryIndexes) {
      if (entries[entryIndex].status == "found") {
        progress.moveTotal += entries[entryIndex].actionIndexes.size();
      }
    }
  }
  for (const std::size_t entryIndex : entryIndexes) {
    std::vector<std::size_t> actionIndexes;
    {
      std::lock_guard lock(mutex);
      if (entries[entryIndex].status != "found") {
        continue;  // Ignored, or already moved.
      }
      actionIndexes = entries[entryIndex].actionIndexes;
      entries[entryIndex].status = "moving";
    }
    std::size_t entryMoved = 0;
    std::size_t entrySkipped = 0;
    bool keptCopyGone = false;
    for (const std::size_t actionIndex : actionIndexes) {
      const CleanupAction& action = foundActions[actionIndex];
      try {
        if (checkStillThere) {
          // A duplicate only moves while the copy that stays is still there, so mail deleted or
          // moved since the scan never leaves the user without any copy in place.
          if (action.reason == CleanupReason::Duplicate &&
              !isStillThere(action.keptMessageAccountName, action.keptMessageIdentifier,
                            action.keptMessageFolderIdentifier)) {
            keptCopyGone = true;
            ++entrySkipped;
            log("Skipped \"" + action.message.subject.substr(0, 80) + "\" in " + accountAddress(action.message.accountName) +
                ": the copy that would stay is gone or was moved since the preview");
            continue;
          }
          if (!isStillThere(action.message.accountName, action.message.identifier, action.message.folderIdentifier)) {
            ++entrySkipped;
            log("Skipped \"" + action.message.subject.substr(0, 80) + "\" in " + accountAddress(action.message.accountName) +
                ": it is no longer in " + action.message.folderPath);
            continue;
          }
        }
        mover->moveToDuplicates(action);
        ++entryMoved;
        std::string line;
        {
          std::lock_guard lock(mutex);
          ++progress.moveDone;
          if (progress.moveDone % 10 == 0 || progress.moveDone == progress.moveTotal) {
            line = "Moved " + std::to_string(progress.moveDone) + " of " + std::to_string(progress.moveTotal) + " · \"" +
                   action.message.subject.substr(0, 80) + "\" from " + accountAddress(action.message.accountName);
          }
        }
        if (!line.empty()) {
          log(line);
        }
      } catch (const std::exception& moveError) {
        log("FAILED " + action.message.accountName + " | " + action.message.folderPath + " | " +
            action.message.subject + ": " + moveError.what());
      }
    }
    const std::size_t entryFailed = actionIndexes.size() - entryMoved - entrySkipped;
    windowMoved += entryMoved;
    windowFailed += entryFailed;
    windowSkipped += entrySkipped;
    std::lock_guard lock(mutex);
    movedCount += entryMoved;
    failedCount += entryFailed;
    skippedCount += entrySkipped;
    if (entryFailed > 0) {
      entries[entryIndex].status = entryMoved == 0 ? "failed" : "partlyMoved";
    } else {
      entries[entryIndex].status = entryMoved > 0 ? "moved" : "skipped";
    }
    // A window with a failure, or with duplicates whose kept copy went away, is checked again next time.
    const auto windowIterator = windowIndexByEntry.find(entryIndex);
    if ((entryFailed > 0 || keptCopyGone) && windowIterator != windowIndexByEntry.end()) {
      windowHadFailures[windowIterator->second] = true;
    }
  }
  return std::to_string(windowMoved) + " moved" + (windowFailed > 0 ? ", " + std::to_string(windowFailed) + " failed" : "") +
         (windowSkipped > 0 ? ", " + std::to_string(windowSkipped) + " skipped" : "");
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
    log("Moving " + std::to_string(foundEntries.size()) + " previewed results: " + moveEntries(foundEntries, true));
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
    {
      // The preview's results are used up: the run now counts as a clean, and a later Clean scans again.
      std::lock_guard lock(mutex);
      mode = BatchMode::Clean;
    }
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
    scanFrom(windowContaining(currentTime, windowSize));
  } catch (const std::exception& runError) {
    log(std::string("Error: ") + runError.what());
    std::lock_guard lock(mutex);
    state = "failed";
    error = runError.what();
    stoppedAt = std::chrono::steady_clock::now();
  }
  busy = false;
}

bool BatchJob::canCleanFromPreview(const std::string& period) const {
  std::lock_guard lock(mutex);
  const std::string requestedPeriod = period == "day" || period == "week" || period == "month" ? period : "all";
  return mode == BatchMode::Preview && (state == "finished" || state == "paused") && !busy &&
         requestedPeriod == periodName && std::chrono::steady_clock::now() - stoppedAt < previewReuseTime;
}

void BatchJob::cleanFromPreview() {
  std::lock_guard work(workMutex);
  busy = true;
  pauseRequested = false;
  {
    std::lock_guard lock(mutex);
    mode = BatchMode::Clean;
    state = "moving";
    error.clear();
  }
  try {
    log("Cleaning with the preview's results, without scanning again.");
    if (!mover) {
      connect();
    }
    moveFoundLocked();
    if (resumeWindow) {
      log("The preview was paused; cleaning the rest.");
      setState("running");
      scanFrom(*resumeWindow);
    } else {
      setState("finished");
    }
  } catch (const std::exception& cleanError) {
    log(std::string("Error: ") + cleanError.what());
    std::lock_guard lock(mutex);
    state = "failed";
    error = cleanError.what();
    stoppedAt = std::chrono::steady_clock::now();
  }
  busy = false;
}

void BatchJob::scanFrom(DateWindow window) {
  const DuplicateFinder duplicateFinder(settings.masterAccount, contentJudge.get(), settings.matchThreshold,
                                        settings.gemini.smartMatchLevel);
  const VerificationCodeDetector verificationDetector(
    settings.verificationPhrases, std::chrono::days(settings.verificationCodeMaximumAgeDays), contentJudge.get());

  resumeWindow.reset();
  while (true) {
    if (mode == BatchMode::Preview && moveRequested) {
      moveFoundLocked();
    }
    if (pauseRequested) {
      log("Paused. The next run continues from here.");
      resumeWindow = window;
      setState("paused");
      break;
    }
    std::chrono::sys_seconds oldest;
    {
      std::lock_guard lock(mutex);
      oldest = oldestMail;
    }
    if (periodStart && window.end <= *periodStart) {
      log("Reached the start of the chosen period (the last " + periodName + ").");
      if (mode == BatchMode::Preview && moveRequested) {
        moveFoundLocked();
      }
      setState("finished");
      break;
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

    // The window that holds the start of a chosen period is only scanned from that point, and
    // is not recorded as cleaned, so a later full run still covers the rest of it.
    DateWindow scanned = window;
    const bool partial = periodStart && *periodStart > window.start;
    if (partial) {
      scanned.start = *periodStart;
    }
    // Labels end today rather than at the end of the current week or month.
    scanned.end = std::min(scanned.end, windowContaining(currentTime, WindowSize::Day).end);
    {
      std::lock_guard lock(mutex);
      currentWindow = scanned;
    }
    auto messages = scanWindow(scanned);
    if (periodStart) {
      // The server searches by whole days in its own time zone; keep exactly the chosen period.
      std::erase_if(messages, [&](const EmailMessage& message) { return message.receivedTime < *periodStart; });
    }
    setPhase("matching");
    log("Matching " + std::to_string(messages.size()) + " messages from " + windowLabel(scanned) + "…");
    // Flagged email can be protected from duplicate and verification-code cleaning; rules see all.
    std::vector<EmailMessage> cleanable;
    for (const auto& message : messages) {
      if (!(settings.protectFlaggedEmails && message.isFlagged)) {
        cleanable.push_back(message);
      }
    }
    // Matching runs without the lock: Gemini's progress is logged as it goes, and log() takes
    // the lock itself.
    const auto ruleActions = RuleEngine(settings.rules, currentTime).apply(messages);
    const auto cleanupActions =
      MailboxCleaner::mergeActions(duplicateFinder.findDuplicates(cleanable),
                                   verificationDetector.findOldVerificationCodes(cleanable, currentTime));
    std::vector<CleanupAction> actions;
    {
      std::lock_guard lock(mutex);  // The ignore list changes when the user ticks Ignore.
      // Rules are checked in the same pass; an email a rule acts on is not also moved as a duplicate.
      actions = giveRulesPriority(ignoreList.removeIgnored(ruleActions, messages),
                                  ignoreList.removeIgnored(cleanupActions, messages));
    }
    auto windowEntries = buildPreviewEntries(actions, messages, settings);

    const std::size_t windowIndex = scannedWindows.size();
    scannedWindows.push_back(window);
    windowHadFailures.push_back(partial);  // A partly scanned window is never recorded as cleaned.
    std::vector<std::size_t> newEntryIndexes;
    {
      std::lock_guard lock(mutex);
      const std::size_t actionOffset = foundActions.size();
      for (auto action : actions) {
        action.message.bodyText.clear();  // Bodies are only needed while matching.
        foundActions.push_back(std::move(action));
      }
      for (auto& previewEntry : windowEntries) {
        Entry entry{previewEntry.kind, std::move(previewEntry.details), windowLabel(scanned), "found", {},
                    std::move(previewEntry.messageKeys)};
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
      summary += ": " + moveEntries(newEntryIndexes, false);
      if (!windowHadFailures[windowIndex] && !isOpenWindow) {
        processedRanges.add(window);
      }
    }
    log(windowLabel(scanned) + ": " + summary);
    window = windowBefore(window, windowSize);
  }
}

nlohmann::json BatchJob::status() const {
  std::lock_guard lock(mutex);
  std::size_t duplicateGroups = 0;
  std::size_t verificationCodes = 0;
  std::size_t ruleMatches = 0;
  std::size_t waitingToMove = 0;
  std::size_t ignoredCount = 0;
  for (const auto& entry : entries) {
    ignoredCount += entry.status == "ignored" ? 1 : 0;
    (entry.kind == "duplicate" ? duplicateGroups : entry.kind == "rule" ? ruleMatches : verificationCodes)++;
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
    {"period", periodName},
    {"resultsPerPage", settings.resultsPerPage},
    {"currentWindow",
     currentWindow.end == std::chrono::sys_seconds{} ? nlohmann::json() : nlohmann::json(windowLabel(currentWindow))},
    {"oldestMail", oldestMail == std::chrono::sys_seconds{} ? nlohmann::json() : nlohmann::json(formatIsoTimestamp(oldestMail))},
    {"windowsScanned", windowsScanned},
    {"windowsSkipped", windowsSkipped},
    {"entryCount", entries.size()},
    {"duplicateGroups", duplicateGroups},
    {"verificationCodes", verificationCodes},
    {"ruleMatches", ruleMatches},
    {"waitingToMove", waitingToMove},
    {"ignoredCount", ignoredCount},
    {"movedCount", movedCount},
    {"failedCount", failedCount},
    {"skippedCount", skippedCount},
    {"progress",
     {{"phase", progress.phase},
      {"account", progress.account},
      {"folder", progress.folder},
      {"folderDone", progress.folderDone},
      {"folderTotal", progress.folderTotal},
      {"windowMessages", progress.windowMessages},
      {"totalMessages", progress.totalMessages},
      {"lastSubject", progress.lastSubject},
      {"lastSender", progress.lastSender},
      {"lastReceived", progress.lastReceived},
      {"geminiRequests", progress.geminiRequests},
      {"moveDone", progress.moveDone},
      {"moveTotal", progress.moveTotal}}},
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
