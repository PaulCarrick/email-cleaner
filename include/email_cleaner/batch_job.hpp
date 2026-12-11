#pragma once

#include <atomic>
#include <chrono>
#include <deque>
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

  // Scans window by window until the oldest mail, a pause, or an error. Blocks; run it on its own thread.
  void run();

  // Moves everything a preview has found so far. Called by run() between windows when requested,
  // or on its own thread once the scan has stopped.
  void moveFound();

  // Adds a line to the run's log, such as sign-in instructions printed while connecting.
  void appendLog(const std::string& line) { log(line); }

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
    std::string status;  // "found", "moved", "partlyMoved" or "failed"
    std::vector<std::size_t> actionIndexes;  // into foundActions
  };

  void log(const std::string& line);
  void setState(const std::string& newState);
  void connect();
  std::vector<EmailMessage> scanWindow(const DateWindow& window);
  std::string moveEntries(const std::vector<std::size_t>& entryIndexes);
  void moveFoundLocked();
  std::string windowLabel(const DateWindow& window) const;

  Settings settings;
  BatchMode mode;
  ProviderFactory providerFactory;
  const HttpClient* httpClient;
  std::unique_ptr<ContentJudge> contentJudge;
  std::unique_ptr<MoveJournal> journal;
  std::unique_ptr<MessageMover> mover;
  ProcessedRanges processedRanges;
  WindowSize windowSize;
  std::chrono::sys_seconds currentTime;
  std::string runIdentifier;

  // Only the worker thread touches these.
  std::map<std::string, std::unique_ptr<MailProvider>> providers;
  std::map<std::string, std::vector<MailFolder>> foldersByAccount;
  std::vector<DateWindow> scannedWindows;
  std::map<std::size_t, std::size_t> windowIndexByEntry;
  std::vector<bool> windowHadFailures;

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
  std::size_t movedCount = 0;
  std::size_t failedCount = 0;
  std::atomic<bool> pauseRequested{false};
  std::atomic<bool> moveRequested{false};
  std::atomic<bool> busy{false};
  std::mutex workMutex;  // One scan or move at a time.
};

}  // namespace email_cleaner
