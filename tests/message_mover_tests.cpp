#include <filesystem>

#include <gtest/gtest.h>

#include "email_cleaner/message_mover.hpp"
#include "test_helpers.hpp"

namespace {

struct MoverFixture {
  FakeMailProvider master{"master"};
  FakeMailProvider other{"other"};
  std::filesystem::path journalPath;
  email_cleaner::MoveJournal journal;
  email_cleaner::MessageMover mover;

  explicit MoverFixture(const std::string& name)
    : journalPath(std::filesystem::temp_directory_path() / ("email-cleaner-mover-" + name + ".jsonl")),
      journal((std::filesystem::remove(journalPath), journalPath)),
      mover({{"master", &master}, {"other", &other}}, "master", "Duplicates", journal, "run") {}

  ~MoverFixture() { std::filesystem::remove(journalPath); }

  email_cleaner::CleanupAction actionFor(const std::string& accountName, const std::string& identifier) {
    auto message = makeMessage(identifier, accountName, "2026-01-01T00:00:00Z");
    message.isRead = true;
    return {message, email_cleaner::CleanupReason::Duplicate, "master", "kept"};
  }
};

}  // namespace

TEST(MessageMoverTests, MovesMasterMessageIntoDuplicatesAndRestoresIt) {
  MoverFixture fixture("master");
  const auto identifier = fixture.master.addMessage("INBOX", "raw");
  fixture.mover.moveToDuplicates(fixture.actionFor("master", identifier));
  EXPECT_EQ(fixture.master.countIn("INBOX"), 0u);
  EXPECT_EQ(fixture.master.countIn("Duplicates"), 1u);

  const auto pending = fixture.journal.pendingMoves("run");
  ASSERT_EQ(pending.size(), 1u);
  fixture.mover.restore(pending.front());
  EXPECT_EQ(fixture.master.countIn("INBOX"), 1u);
  EXPECT_EQ(fixture.master.countIn("Duplicates"), 0u);
  EXPECT_TRUE(fixture.journal.pendingMoves("run").empty());
}

TEST(MessageMoverTests, CopiesOtherAccountMessageToMasterAndParksOriginal) {
  MoverFixture fixture("other");
  const auto identifier = fixture.other.addMessage("INBOX", "raw message");
  fixture.mover.moveToDuplicates(fixture.actionFor("other", identifier));
  EXPECT_EQ(fixture.master.countIn("Duplicates"), 1u);
  EXPECT_EQ(fixture.other.countIn("INBOX"), 0u);
  EXPECT_EQ(fixture.other.countIn("Deleted Items"), 1u);
  for (const auto& [copyIdentifier, stored] : fixture.master.messages) {
    EXPECT_EQ(stored.rawMessage, "raw message");
    EXPECT_TRUE(stored.isRead);
  }

  const auto pending = fixture.journal.pendingMoves("run");
  ASSERT_EQ(pending.size(), 1u);
  EXPECT_EQ(pending.front().sourceAccount, "other");
  fixture.mover.restore(pending.front());
  EXPECT_EQ(fixture.other.countIn("INBOX"), 1u);
  EXPECT_EQ(fixture.master.countIn("Duplicates"), 0u);
  EXPECT_EQ(fixture.master.countIn("Deleted Items"), 1u);
}

TEST(MessageMoverTests, RecordsCopyEvenWhenParkingOriginalFails) {
  MoverFixture fixture("parkfail");
  const auto identifier = fixture.other.addMessage("INBOX", "raw");
  fixture.other.failMoves = true;
  EXPECT_THROW(fixture.mover.moveToDuplicates(fixture.actionFor("other", identifier)), std::runtime_error);
  EXPECT_EQ(fixture.master.countIn("Duplicates"), 1u);
  const auto pending = fixture.journal.pendingMoves("run");
  ASSERT_EQ(pending.size(), 1u);
  EXPECT_TRUE(pending.front().originalParkedFolderIdentifier.empty());

  // Restoring removes the copy; the original never left the inbox.
  fixture.other.failMoves = false;
  fixture.mover.restore(pending.front());
  EXPECT_EQ(fixture.master.countIn("Duplicates"), 0u);
  EXPECT_EQ(fixture.other.countIn("INBOX"), 1u);
}

TEST(MessageMoverTests, RestoreFailsWhenMessageWasRemoved) {
  MoverFixture fixture("removed");
  const auto identifier = fixture.master.addMessage("INBOX", "raw");
  fixture.mover.moveToDuplicates(fixture.actionFor("master", identifier));
  fixture.master.messages.clear();
  const auto pending = fixture.journal.pendingMoves("run");
  EXPECT_THROW(fixture.mover.restore(pending.front()), std::runtime_error);
  EXPECT_EQ(fixture.journal.pendingMoves("run").size(), 1u);
}

TEST(MessageMoverTests, EachAccountKeepsItsOwnDuplicatesWhenNotInMaster) {
  FakeMailProvider master("master");
  FakeMailProvider other("other");
  const auto journalPath = std::filesystem::temp_directory_path() / "email-cleaner-mover-own-account.jsonl";
  std::filesystem::remove(journalPath);
  email_cleaner::MoveJournal journal(journalPath);
  email_cleaner::MessageMover mover({{"master", &master}, {"other", &other}}, "master", "Duplicates", journal, "run",
                                    false);
  const auto identifier = other.addMessage("INBOX", "raw");
  auto message = makeMessage(identifier, "other", "2026-01-01T00:00:00Z");
  mover.moveToDuplicates({message, email_cleaner::CleanupReason::Duplicate, "master", "kept"});
  EXPECT_EQ(other.countIn("Duplicates"), 1u);
  EXPECT_EQ(other.countIn("Deleted Items"), 0u);
  EXPECT_EQ(master.countIn("Duplicates"), 0u);

  const auto pending = journal.pendingMoves("run");
  ASSERT_EQ(pending.size(), 1u);
  EXPECT_EQ(pending[0].destinationAccount, "other");
  mover.restore(pending[0]);
  EXPECT_EQ(other.countIn("INBOX"), 1u);
  std::filesystem::remove(journalPath);
}
