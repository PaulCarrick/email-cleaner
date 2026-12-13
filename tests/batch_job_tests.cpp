#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <future>
#include <iostream>

#include <gtest/gtest.h>

#include "email_cleaner/batch_job.hpp"
#include "test_helpers.hpp"

namespace {

const auto thursdayNoon = email_cleaner::parseIsoTimestamp("2026-12-10T12:00:00Z");

struct BatchFixture {
  std::filesystem::path directory;
  email_cleaner::Settings settings;
  FakeMailProvider* master = nullptr;
  FakeMailProvider* other = nullptr;
  std::unique_ptr<FakeMailProvider> masterOwner = std::make_unique<FakeMailProvider>("master");
  std::unique_ptr<FakeMailProvider> otherOwner = std::make_unique<FakeMailProvider>("other");

  explicit BatchFixture(const std::string& name)
    : directory(std::filesystem::temp_directory_path() / ("email-cleaner-batch-" + name)) {
    std::filesystem::remove_all(directory);
    settings.masterAccount = "master";
    settings.accounts = {{"master", "master@example.com", "imap", {}}, {"other", "other@example.com", "imap", {}}};
    settings.moveLogPath = directory / "move-log.jsonl";
    settings.batchWindow = "week";
    settings.verificationPhrases = {"verification code"};
    master = masterOwner.get();
    other = otherOwner.get();
    // This week, and two weeks back.
    master->addScannable("INBOX", makeMessage("", "", "2026-12-09T12:00:00Z", "Hi", "Same body this week"));
    other->addScannable("INBOX", makeMessage("", "", "2026-12-09T12:05:00Z", "Hi", "Same body this week"));
    master->addScannable("INBOX", makeMessage("", "", "2026-11-25T12:00:00Z", "Old", "Same body earlier"));
    master->addScannable("INBOX", makeMessage("", "", "2026-11-25T13:00:00Z", "Old", "Same body earlier"));
    other->addScannable("INBOX", makeMessage("", "", "2026-11-26T12:00:00Z", "Your verification code", "123456"));
  }

  ~BatchFixture() { std::filesystem::remove_all(directory); }

  email_cleaner::BatchJob makeJob(email_cleaner::BatchMode mode) {
    return email_cleaner::BatchJob(
      settings, mode,
      [this](std::ostream&) {
        std::map<std::string, std::unique_ptr<email_cleaner::MailProvider>> providers;
        if (masterOwner) providers["master"] = std::move(masterOwner);
        if (otherOwner) providers["other"] = std::move(otherOwner);
        return providers;
      },
      nullptr, thursdayNoon);
  }
};

}  // namespace

TEST(BatchJobTests, CleanMovesWindowByWindowAndRecordsFinishedWindows) {
  BatchFixture fixture("clean");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Clean);
  job.run();
  const auto status = job.status();
  EXPECT_EQ(status["state"], "finished");
  EXPECT_EQ(status["duplicateGroups"], 2);
  EXPECT_EQ(status["verificationCodes"], 1);
  EXPECT_EQ(status["movedCount"], 3);
  EXPECT_EQ(fixture.master->countIn("Cleanup"), 3u);  // Two duplicate copies and the code, copied from "other".

  // Finished past windows are remembered; the window holding today is not.
  email_cleaner::ProcessedRanges ranges(fixture.directory / "processed-ranges.json");
  const auto thisWeek = email_cleaner::windowContaining(thursdayNoon, email_cleaner::WindowSize::Week);
  EXPECT_FALSE(ranges.covers(thisWeek));
  EXPECT_TRUE(ranges.covers(email_cleaner::windowBefore(thisWeek, email_cleaner::WindowSize::Week)));

  const auto page = job.results(0, 2);
  EXPECT_EQ(page["total"], 3);
  EXPECT_EQ(page["entries"].size(), 2u);
  EXPECT_EQ(page["entries"][0]["status"], "moved");
}

TEST(BatchJobTests, PreviewMovesNothingUntilAsked) {
  BatchFixture fixture("preview");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
  job.run();
  EXPECT_EQ(job.status()["waitingToMove"], 3);
  EXPECT_EQ(fixture.master->countIn("Cleanup"), 0u);
  EXPECT_FALSE(email_cleaner::ProcessedRanges(fixture.directory / "processed-ranges.json").covers(
    email_cleaner::windowBefore(email_cleaner::windowContaining(thursdayNoon, email_cleaner::WindowSize::Week),
                                email_cleaner::WindowSize::Week)));

  job.moveFound();
  EXPECT_EQ(job.status()["movedCount"], 3);
  EXPECT_EQ(job.status()["waitingToMove"], 0);
  EXPECT_EQ(job.status()["mode"], "clean");  // Shown as cleaned; a later Clean scans again.
  EXPECT_FALSE(job.canCleanFromPreview("all"));
  EXPECT_EQ(fixture.master->countIn("Cleanup"), 3u);
}

TEST(BatchJobTests, LaterRunsSkipProcessedWindows) {
  BatchFixture fixture("skip");
  const auto thisWeek = email_cleaner::windowContaining(thursdayNoon, email_cleaner::WindowSize::Week);
  email_cleaner::ProcessedRanges ranges(fixture.directory / "processed-ranges.json");
  auto earlier = email_cleaner::windowBefore(thisWeek, email_cleaner::WindowSize::Week);
  ranges.add(earlier);
  ranges.add(email_cleaner::windowBefore(earlier, email_cleaner::WindowSize::Week));

  auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
  job.run();
  const auto status = job.status();
  EXPECT_EQ(status["windowsSkipped"], 2);
  EXPECT_EQ(status["duplicateGroups"], 1);  // Only this week's.
  EXPECT_EQ(status["verificationCodes"], 0);
}

TEST(BatchJobTests, PauseStopsBeforeTheNextWindow) {
  BatchFixture fixture("pause");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Clean);
  job.requestPause();
  job.run();
  EXPECT_EQ(job.status()["state"], "paused");
  EXPECT_EQ(job.status()["windowsScanned"], 0);
}

TEST(BatchJobTests, ReportsProgressAndLogsEachStep) {
  BatchFixture fixture("progress");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
  job.run();
  const auto status = job.status();
  EXPECT_EQ(status["progress"]["totalMessages"], 5);
  EXPECT_EQ(status["progress"]["phase"], "");
  bool sawScanning = false;
  bool sawFolderCount = false;
  bool sawMatching = false;
  for (const auto& line : status["log"]) {
    const std::string text = line.get<std::string>();
    sawScanning = sawScanning || text.rfind("Scanning ", 0) == 0;
    sawFolderCount = sawFolderCount || text.find(" of 2 · ") != std::string::npos;
    sawMatching = sawMatching || text.rfind("Matching ", 0) == 0;
  }
  EXPECT_TRUE(sawScanning);
  EXPECT_TRUE(sawFolderCount);
  EXPECT_TRUE(sawMatching);
}

TEST(BatchJobTests, IgnoredEntriesAreNotMovedAndStayIgnoredNextRun) {
  BatchFixture fixture("ignore");
  {
    auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
    job.run();
    EXPECT_TRUE(job.setIgnored(0, true));
    EXPECT_EQ(job.results(0, 1)["entries"][0]["status"], "ignored");
    EXPECT_EQ(job.status()["ignoredCount"], 1);
    job.moveFound();
    EXPECT_EQ(job.results(0, 1)["entries"][0]["status"], "ignored");
    EXPECT_FALSE(job.setIgnored(1, true));  // Already moved.
  }
}

TEST(BatchJobTests, PeriodLimitStopsAtTheStartOfThePeriod) {
  BatchFixture fixture("period");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Clean);
  job.limitToPeriod("week");  // Thursday noon back to the Thursday before.
  job.run();
  const auto status = job.status();
  EXPECT_EQ(status["state"], "finished");
  EXPECT_EQ(status["duplicateGroups"], 1);    // Only this week's pair.
  EXPECT_EQ(status["verificationCodes"], 0);  // The old code is three weeks back.
  // The week before was only partly scanned, so it is not recorded as cleaned.
  const auto thisWeek = email_cleaner::windowContaining(thursdayNoon, email_cleaner::WindowSize::Week);
  EXPECT_FALSE(email_cleaner::ProcessedRanges(fixture.directory / "processed-ranges.json")
                 .covers(email_cleaner::windowBefore(thisWeek, email_cleaner::WindowSize::Week)));
}

TEST(BatchJobTests, LastDayMeansTodayOnly) {
  BatchFixture fixture("today");
  // Two copies received today (the fixture's "now" is Thursday, December 10 at noon UTC).
  fixture.master->addScannable("INBOX", makeMessage("", "", "2026-12-10T11:00:00Z", "Today", "Same body arriving today"));
  fixture.other->addScannable("INBOX", makeMessage("", "", "2026-12-10T11:30:00Z", "Today", "Same body arriving today"));
  auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
  job.limitToPeriod("day");
  job.run();
  const auto status = job.status();
  EXPECT_EQ(status["period"], "day");
  // Only today's pair; yesterday's (December 9) pair is outside the period. Which calendar day
  // noon UTC falls on depends on the time zone, so allow the pair from today only.
  const auto page = job.results(0, 10);
  for (const auto& entry : page["entries"]) {
    for (const auto& copy : entry["details"]["copies"]) {
      EXPECT_EQ(copy["received"].get<std::string>().substr(0, 10), "2026-12-10");
    }
  }
}

TEST(BatchJobTests, ProtectedSendersAreNeverCleaned) {
  BatchFixture fixture("protected");
  fixture.settings.protectedSenders = {"news@example.com"};  // The fixture's sender.
  auto job = fixture.makeJob(email_cleaner::BatchMode::Clean);
  job.run();
  EXPECT_EQ(job.status()["entryCount"], 0);
  EXPECT_EQ(fixture.master->countIn("Cleanup"), 0u);
}

TEST(BatchJobTests, DuplicatesGoToAnExistingNestedFolder) {
  BatchFixture fixture("nested");
  fixture.settings.duplicatesFolderName = "Cleanup/Duplicates";
  fixture.master->folderList.push_back({"Cleanup.Duplicates", "Cleanup/Duplicates", "Cleanup", ""});
  auto job = fixture.makeJob(email_cleaner::BatchMode::Clean);
  job.run();
  EXPECT_EQ(fixture.master->countIn("Cleanup.Duplicates"), 3u);
  EXPECT_EQ(fixture.master->countIn("Cleanup"), 0u);
}

TEST(BatchJobTests, FlaggedEmailIsNotMovedAsADuplicateUnlessAllowed) {
  for (const bool protectFlagged : {true, false}) {
    BatchFixture fixture(protectFlagged ? "flagged-on" : "flagged-off");
    fixture.settings.protectFlaggedEmails = protectFlagged;
    // Flag this week's copy in "other", which would otherwise move.
    fixture.other->scannable[0].isFlagged = true;
    auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
    job.limitToPeriod("week");
    job.run();
    EXPECT_EQ(job.status()["duplicateGroups"], protectFlagged ? 0 : 1);
  }
}

namespace {

// Scores every look-alike pair as identical, like Gemini would for near-copies.
class AlwaysSameJudge : public email_cleaner::ContentJudge {
public:
  std::vector<int> scoreSimilarity(const std::vector<email_cleaner::EmailMessage>&,
                                   const std::vector<std::pair<std::size_t, std::size_t>>& pairs) override {
    return std::vector<int>(pairs.size(), 100);
  }
  bool isVerificationCode(const email_cleaner::EmailMessage&) override { return true; }
};

}  // namespace

// Gemini's progress lines are logged while matching; that once locked the job's own mutex twice
// ("resource deadlock would occur" on Windows, a hang elsewhere).
TEST(BatchJobTests, SmartMatchingLogsWithoutDeadlocking) {
  BatchFixture fixture("smart-matching");
  fixture.master->addScannable(
    "INBOX", makeMessage("", "", "2026-12-09T13:00:00Z", "News",
                         "The weekly newsletter about gardens, birds and the weather in the valley this week"));
  fixture.other->addScannable(
    "INBOX", makeMessage("", "", "2026-12-09T13:05:00Z", "News",
                         "The weekly newsletter about gardens, birds and the weather in the valley this week!!"));
  auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
  job.useContentJudge(std::make_unique<AlwaysSameJudge>());

  auto finished = std::async(std::launch::async, [&job] { job.run(); });
  if (finished.wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
    std::cerr << "The batch job did not finish: matching deadlocked.\n";
    std::abort();  // The stuck thread can't be joined.
  }
  finished.get();
  const auto status = job.status();
  EXPECT_NE(status.value("state", std::string()), "failed") << status.dump();
  EXPECT_GT(status["progress"].value("geminiRequests", 0), 0) << status.dump();
}


namespace {

// The identifier of the scannable message with this subject and received time.
std::string findScannable(const FakeMailProvider& provider, const std::string& subject, const std::string& received) {
  for (const auto& message : provider.scannable) {
    if (message.subject == subject && message.receivedTime == email_cleaner::parseIsoTimestamp(received)) {
      return message.identifier;
    }
  }
  return {};
}

}  // namespace

TEST(BatchJobTests, CleanAfterAPreviewMovesItsResultsWithoutScanningAgain) {
  BatchFixture fixture("clean-from-preview");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
  job.run();
  EXPECT_TRUE(job.canCleanFromPreview("all"));
  EXPECT_FALSE(job.canCleanFromPreview("week"));  // A different period needs its own scan.
  const std::size_t scansBefore = fixture.master->scanCount + fixture.other->scanCount;

  job.cleanFromPreview();
  const auto status = job.status();
  EXPECT_EQ(status["state"], "finished");
  EXPECT_EQ(status["mode"], "clean");
  EXPECT_EQ(status["movedCount"], 3);
  EXPECT_EQ(status["skippedCount"], 0);
  EXPECT_EQ(fixture.master->scanCount + fixture.other->scanCount, scansBefore);
  EXPECT_EQ(fixture.master->countIn("Cleanup"), 3u);
  EXPECT_FALSE(job.canCleanFromPreview("all"));  // It is a clean now.

  // The preview's past windows are now recorded as cleaned.
  const auto thisWeek = email_cleaner::windowContaining(thursdayNoon, email_cleaner::WindowSize::Week);
  email_cleaner::ProcessedRanges ranges(fixture.directory / "processed-ranges.json");
  EXPECT_TRUE(ranges.covers(email_cleaner::windowBefore(thisWeek, email_cleaner::WindowSize::Week)));
}

TEST(BatchJobTests, CleanAfterAPreviewLeavesOutMatchesIgnoredSince) {
  BatchFixture fixture("clean-from-preview-ignored");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
  job.run();
  EXPECT_TRUE(job.setIgnored(0, true));
  job.cleanFromPreview();
  EXPECT_EQ(job.results(0, 1)["entries"][0]["status"], "ignored");
  EXPECT_EQ(job.status()["movedCount"], 2);
}

TEST(BatchJobTests, CleanAfterAPreviewSkipsMailThatChangedOnTheServer) {
  BatchFixture fixture("clean-from-preview-changed");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
  job.run();
  // Since the preview: the copy in "other" this week was deleted, and the kept copy of the
  // earlier duplicate pair was moved to another folder.
  fixture.other->messages.erase(findScannable(*fixture.other, "Hi", "2026-12-09T12:05:00Z"));
  const std::string keptEarlier = findScannable(*fixture.master, "Old", "2026-11-25T12:00:00Z");
  fixture.master->messages[keptEarlier].folderIdentifier = "Archive";
  const std::string copyEarlier = findScannable(*fixture.master, "Old", "2026-11-25T13:00:00Z");

  job.cleanFromPreview();
  const auto status = job.status();
  EXPECT_EQ(status["movedCount"], 1);  // Only the verification code.
  EXPECT_EQ(status["skippedCount"], 2);
  EXPECT_EQ(status["failedCount"], 0);
  EXPECT_EQ(fixture.master->messages.at(copyEarlier).folderIdentifier, "INBOX");  // Left in place.

  // The week whose kept copy went away is checked again next time.
  const auto thisWeek = email_cleaner::windowContaining(thursdayNoon, email_cleaner::WindowSize::Week);
  const auto twoWeeksBack = email_cleaner::windowBefore(email_cleaner::windowBefore(thisWeek, email_cleaner::WindowSize::Week),
                                                        email_cleaner::WindowSize::Week);
  email_cleaner::ProcessedRanges ranges(fixture.directory / "processed-ranges.json");
  EXPECT_FALSE(ranges.covers(twoWeeksBack));
}

TEST(BatchJobTests, CleanAfterAPausedPreviewCleansTheRest) {
  BatchFixture fixture("clean-from-paused-preview");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Preview);
  job.requestPause();
  job.run();
  EXPECT_EQ(job.status()["state"], "paused");
  EXPECT_TRUE(job.canCleanFromPreview("all"));
  job.cleanFromPreview();
  EXPECT_EQ(job.status()["state"], "finished");
  EXPECT_EQ(job.status()["movedCount"], 3);
}

TEST(BatchJobTests, OnlyAPreviewCanBeCleanedFrom) {
  BatchFixture fixture("clean-is-not-reused");
  auto job = fixture.makeJob(email_cleaner::BatchMode::Clean);
  job.run();
  EXPECT_FALSE(job.canCleanFromPreview("all"));
}
