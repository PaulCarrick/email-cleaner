#include <filesystem>

#include <gtest/gtest.h>

#include "email_cleaner/move_journal.hpp"

namespace {

std::filesystem::path temporaryJournalPath(const std::string& name) {
  const auto path = std::filesystem::temp_directory_path() / ("email-cleaner-test-" + name + ".jsonl");
  std::filesystem::remove(path);
  return path;
}

}  // namespace

TEST(MoveJournalTests, ReturnsUnrestoredMovesForRun) {
  const auto path = temporaryJournalPath("pending");
  email_cleaner::MoveJournal journal(path);
  email_cleaner::MoveRecord first;
  first.recordIdentifier = "run1-1";
  first.runIdentifier = "run1";
  first.sourceFolderPath = "INBOX";
  first.senderAddress = "news@example.com";
  first.receivedAt = "2026-01-01T10:00:00Z";
  email_cleaner::MoveRecord second = first;
  second.recordIdentifier = "run1-2";
  email_cleaner::MoveRecord third = first;
  third.recordIdentifier = "run2-1";
  third.runIdentifier = "run2";
  journal.recordMove(first);
  journal.recordMove(second);
  journal.recordMove(third);
  journal.recordRestore("run1-1");

  const auto runOne = journal.pendingMoves("run1");
  ASSERT_EQ(runOne.size(), 1u);
  EXPECT_EQ(runOne.front().recordIdentifier, "run1-2");
  EXPECT_EQ(runOne.front().sourceFolderPath, "INBOX");
  EXPECT_EQ(runOne.front().senderAddress, "news@example.com");
  EXPECT_EQ(runOne.front().receivedAt, "2026-01-01T10:00:00Z");
  EXPECT_EQ(journal.pendingMoves("").size(), 2u);
  std::filesystem::remove(path);
}

TEST(MoveJournalTests, MissingJournalHasNothingPending) {
  email_cleaner::MoveJournal journal(temporaryJournalPath("missing"));
  EXPECT_TRUE(journal.pendingMoves("").empty());
}

TEST(MoveJournalTests, SummarizesRunsNewestFirst) {
  const auto path = temporaryJournalPath("summary");
  email_cleaner::MoveJournal journal(path);
  for (const auto& [record, run] : std::vector<std::pair<std::string, std::string>>{
         {"a-1", "a"}, {"a-2", "a"}, {"b-1", "b"}}) {
    email_cleaner::MoveRecord move;
    move.recordIdentifier = record;
    move.runIdentifier = run;
    journal.recordMove(move);
  }
  journal.recordRestore("a-2");
  const auto runs = journal.summarizeRuns();
  ASSERT_EQ(runs.size(), 2u);
  EXPECT_EQ(runs[0].runIdentifier, "b");
  EXPECT_EQ(runs[1].movedCount, 2u);
  EXPECT_EQ(runs[1].restoredCount, 1u);
  std::filesystem::remove(path);
}
