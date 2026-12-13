#pragma once

#include <atomic>
#include <chrono>
#include <deque>
#include <optional>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "email_cleaner/cleanup_preview.hpp"
#include "email_cleaner/content_judge.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/ignore_list.hpp"
#include "email_cleaner/message_mover.hpp"
#include "email_cleaner/move_journal.hpp"
#include "email_cleaner/date_windows.hpp"
#include "email_cleaner/email_message.hpp"
#include "email_cleaner/mail_provider.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

enum class BatchMode { Preview, Clean };

// One run of the background service. It works through calendar windows from today back to the
// oldest mail, finding duplicates and old verification codes within each window. In Clean mode
// it moves them as it goes and records each finished window as processed, so later runs skip
// it; in Preview mode it only lists them until asked to move what it has found. Results are kept
// as entries the app reads a page at a time while the run continues. All public methods are
// safe to call from other threads.
class BatchJob {
public:
  // Creates mail providers for the run; tests give in-memory ones.
  using ProviderFactory = std::function<std::map<std::string, std::unique_ptr<MailProvider>>(std::ostream& log)>;

  // httpClient is used for Gemini when the settings turn it on; it must outlive the job.
  BatchJob(Settings settings, BatchMode mode, ProviderFactory providerFactory, const HttpClient* httpClient,
           std::chrono::sys_seconds currentTime = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));

  // Limits the run to mail from the last "day", "week" or "month"; "all" (the default) has no limit.
  void limitToPeriod(const std::string& period);

  // Scans window by window until the oldest mail, a pause, or an error. Blocks; run it on its own thread.
  void run();

  // Moves everything a preview has found so far. Called by run() between windows when requested,
  // or on its own thread once the scan has stopped.
  void moveFound();

  // How long after a preview stops that Clean uses its results instead of scanning again.
  static constexpr std::chrono::minutes previewReuseTime{60};

  // True when this is a preview of the given period that finished or paused less than
  // previewReuseTime ago, so Clean can act on what it found.
  bool canCleanFromPreview(const std::string& period) const;

  // Turns a stopped preview into a clean: moves what the preview found (leaving out anything
  // ignored since, and skipping emails that are no longer where the preview saw them), records
  // its windows as cleaned, and, when the preview was paused, cleans the rest. Blocks; run it on
  // its own thread.
  void cleanFromPreview();

  // Uses this judge in place of Gemini (for tests). Its requests are counted and logged like Gemini's.
  void useContentJudge(std::unique_ptr<ContentJudge> judge) { injectedJudge = std::move(judge); }

  // Adds a line to the run's log, such as sign-in instructions printed while connecting.
  void appendLog(const std::string& line) { log(line); }

  // Marks a found entry as ignored (left out of Move, and never a match again) or undoes that.
  // Returns false when the entry cannot be changed, for example because it was already moved.
  bool setIgnored(std::size_t entryIndex, bool ignored);

  void requestPause();
  void requestMoveFound();
  bool isBusy() const;

  nlohmann::json status() const;
  nlohmann::json results(std::size_t offset, std::size_t limit) const;

private:
  struct Entry {
    std::string kind;
    nlohmann::json details;
    std::string windowLabel;
    std::string status;  // "found", "ignored", "moving", "moved", "partlyMoved", "skipped" or "failed"
    std::vector<std::size_t> actionIndexes;  // into foundActions
    std::vector<std::string> messageKeys;
  };

  // What the run is doing right now, shown live in the app.
  struct Progress {
    std::string phase;  // "connecting", "scanning", "matching", "moving" or empty
    std::string account;
    std::string folder;
    std::size_t folderDone = 0;
    std::size_t folderTotal = 0;
    std::size_t windowMessages = 0;
    std::size_t totalMessages = 0;
    std::string lastSubject;
    std::string lastSender;
    std::string lastReceived;
    std::size_t geminiRequests = 0;
    std::size_t moveDone = 0;
    std::size_t moveTotal = 0;
  };

  void log(const std::string& line);
  void setPhase(const std::string& phase);
  std::string accountAddress(const std::string& accountName) const;
  void setState(const std::string& newState);
  void connect();
  std::vector<EmailMessage> scanWindow(const DateWindow& window);
  // Works back from window to the oldest mail or the start of the period, until paused.
  void scanFrom(DateWindow window);
  // checkStillThere: first confirm that each email, and for duplicates the kept copy, is still
  // where the scan saw it (for results found earlier, such as a preview's).
  std::string moveEntries(const std::vector<std::size_t>& entryIndexes, bool checkStillThere);
  bool isStillThere(const std::string& accountName, const std::string& messageIdentifier,
                    const std::string& folderIdentifier);
  void moveFoundLocked();
  std::string windowLabel(const DateWindow& window) const;

  Settings settings;
  BatchMode mode;
  ProviderFactory providerFactory;
  const HttpClient* httpClient;
  std::unique_ptr<ContentJudge> injectedJudge;
  std::unique_ptr<ContentJudge> geminiJudge;
  std::unique_ptr<ContentJudge> contentJudge;
  std::unique_ptr<MoveJournal> journal;
  std::unique_ptr<MessageMover> mover;
  ProcessedRanges processedRanges;
  IgnoreList ignoreList;
  WindowSize windowSize;
  std::chrono::sys_seconds currentTime;
  std::string runIdentifier;
  std::optional<std::chrono::sys_seconds> periodStart;
  std::string periodName = "all";

  // Only the worker thread touches these.
  std::map<std::string, std::unique_ptr<MailProvider>> providers;
  std::map<std::string, std::vector<MailFolder>> foldersByAccount;
  std::vector<DateWindow> scannedWindows;
  std::map<std::size_t, std::size_t> windowIndexByEntry;
  std::vector<bool> windowHadFailures;
  std::optional<DateWindow> resumeWindow;  // Where a paused run would go on.

  mutable std::mutex mutex;
  std::string state = "starting";
  std::string error;
  std::deque<std::string> logLines;
  std::size_t logLineCount = 0;
  std::vector<Entry> entries;
  std::vector<CleanupAction> foundActions;
  DateWindow currentWindow{};
  std::chrono::sys_seconds oldestMail{};
  std::size_t windowsScanned = 0;
  std::size_t windowsSkipped = 0;
  Progress progress;
  std::size_t movedCount = 0;
  std::size_t failedCount = 0;
  std::size_t skippedCount = 0;
  std::chrono::steady_clock::time_point stoppedAt{};
  std::atomic<bool> pauseRequested{false};
  std::atomic<bool> moveRequested{false};
  std::atomic<bool> busy{false};
  std::mutex workMutex;  // One scan or move at a time.
};

}  // namespace email_cleaner
