#include <algorithm>

#include <gtest/gtest.h>

#include "email_cleaner/duplicate_finder.hpp"
#include "test_helpers.hpp"

using email_cleaner::CleanupReason;
using email_cleaner::DuplicateFinder;

namespace {

bool containsMessage(const std::vector<email_cleaner::CleanupAction>& actions, const std::string& identifier) {
  return std::any_of(actions.begin(), actions.end(),
                     [&](const auto& action) { return action.message.identifier == identifier; });
}

}  // namespace

TEST(DuplicateFinderTests, KeepsMasterCopyOfSameContentInSeveralAccounts) {
  const DuplicateFinder finder("master", nullptr);
  const auto actions = finder.findDuplicates({
    makeMessage("a", "other", "2026-01-01T10:00:00Z"),
    makeMessage("b", "master", "2026-01-01T10:00:05Z"),
    makeMessage("c", "third", "2026-01-01T10:00:09Z"),
  });
  ASSERT_EQ(actions.size(), 2u);
  EXPECT_TRUE(containsMessage(actions, "a"));
  EXPECT_TRUE(containsMessage(actions, "c"));
  for (const auto& action : actions) {
    EXPECT_EQ(action.reason, CleanupReason::Duplicate);
    EXPECT_EQ(action.keptMessageIdentifier, "b");
  }
}

TEST(DuplicateFinderTests, MatchesOnContentOnlyIgnoringSenderAndTime) {
  const DuplicateFinder finder("master", nullptr);
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Hi", "Body", "alice@example.com"),
    makeMessage("second", "other", "2026-03-01T10:00:00Z", "Hi", "Body", "bob@example.com"),
  });
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions.front().message.identifier, "second");
}

TEST(DuplicateFinderTests, KeepsOldestWhenNoCopyIsInMaster) {
  const DuplicateFinder finder("master", nullptr);
  const auto actions = finder.findDuplicates({
    makeMessage("later", "one", "2026-01-01T10:05:00Z"),
    makeMessage("earliest", "two", "2026-01-01T10:00:00Z"),
  });
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions.front().message.identifier, "later");
  EXPECT_EQ(actions.front().keptMessageIdentifier, "earliest");
}

TEST(DuplicateFinderTests, FindsDuplicatesWithinMasterAccount) {
  const DuplicateFinder finder("master", nullptr);
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z"),
    makeMessage("second", "master", "2026-01-01T10:01:00Z"),
  });
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions.front().message.identifier, "second");
}

TEST(DuplicateFinderTests, ContentMatchIgnoresCaseAndWhitespace) {
  const DuplicateFinder finder("master", nullptr);
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Weekly  Update", "Hello\r\n there"),
    makeMessage("second", "other", "2026-01-01T10:01:00Z", "weekly update", "hello there"),
  });
  EXPECT_EQ(actions.size(), 1u);
}

TEST(DuplicateFinderTests, DifferentBodiesAreNotDuplicatesWithoutJudge) {
  const DuplicateFinder finder("master", nullptr);
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Receipt", "Order 1"),
    makeMessage("second", "other", "2026-01-01T10:00:00Z", "Receipt", "Order 2"),
  });
  EXPECT_TRUE(actions.empty());
}

TEST(DuplicateFinderTests, EmptyBodiesAreNeverMatched) {
  const DuplicateFinder finder("master", nullptr);
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Hi", ""),
    makeMessage("second", "other", "2026-01-01T10:00:00Z", "Hi", ""),
  });
  EXPECT_TRUE(actions.empty());
}

namespace {

const std::string newsletter =
  "Hello friend, here is this week's roundup of the best deals in our store. Garden tools are "
  "twenty percent off, and every order over fifty dollars ships free until Sunday night. Read more ";

}  // namespace

TEST(DuplicateFinderTests, SameBodyWithDifferentSubjectIsDuplicate) {
  const DuplicateFinder finder("master", nullptr);
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Weekly deals", "Same body"),
    makeMessage("second", "other", "2026-02-01T10:00:00Z", "Fwd: something else", "Same body", "x@example.com"),
  });
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions.front().message.identifier, "second");
}

TEST(DuplicateFinderTests, JudgeComparesLookAlikeBodiesAndCanMergeThem) {
  FakeContentJudge judge;
  judge.scoreToReturn = 95;
  const DuplicateFinder finder("master", &judge);
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Deals", newsletter + "https://shop.example/a?id=1"),
    makeMessage("second", "other", "2026-01-02T10:00:00Z", "Other subject", newsletter + "https://shop.example/a?id=2"),
    makeMessage("third", "other", "2026-01-03T10:00:00Z", "Deals", newsletter + "https://shop.example/a?id=2"),
    makeMessage("unrelated", "other", "2026-01-01T10:00:00Z", "Deals", "A completely different letter about the school "
                "bake sale next Friday, with a list of who brings cookies and who brings the lemonade stand."),
  });
  ASSERT_EQ(judge.scoreRequests.size(), 1u);
  EXPECT_EQ(judge.scoreRequests.front().size(), 2u);
  EXPECT_EQ(actions.size(), 2u);
  EXPECT_TRUE(containsMessage(actions, "second"));
  EXPECT_TRUE(containsMessage(actions, "third"));
}

TEST(DuplicateFinderTests, JudgeIsNotAskedAboutUnrelatedBodies) {
  FakeContentJudge judge;
  const DuplicateFinder finder("master", &judge);
  finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Same subject", newsletter),
    makeMessage("second", "other", "2026-01-01T10:00:00Z", "Same subject",
                "Minutes of the board meeting: the budget was approved, the roof repair is scheduled for May, "
                "and the next meeting moves to the library on the second Tuesday."),
  });
  EXPECT_TRUE(judge.scoreRequests.empty());
}

TEST(DuplicateFinderTests, JudgeScoreBelowThresholdIsNotAMatch) {
  FakeContentJudge judge;
  judge.scoreToReturn = 89;
  const DuplicateFinder finder("master", &judge, 90);
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Deals", newsletter + "https://shop.example/a?id=1"),
    makeMessage("second", "other", "2026-01-02T10:00:00Z", "Deals", newsletter + "https://shop.example/a?id=2"),
  });
  EXPECT_EQ(judge.scoreRequests.size(), 1u);
  EXPECT_TRUE(actions.empty());
}

TEST(DuplicateFinderTests, WithoutJudgeLookAlikesAreComparedWordByWord) {
  const auto changedBody = std::string(newsletter);
  // Same words with a different tracking link: 100% by words, so a match.
  const DuplicateFinder strict("master", nullptr, 100);
  EXPECT_EQ(strict.findDuplicates({
              makeMessage("first", "master", "2026-01-01T10:00:00Z", "Deals", newsletter + "https://x.example/?t=1"),
              makeMessage("second", "other", "2026-01-02T10:00:00Z", "Deals", newsletter + "https://x.example/?t=2"),
            }).size(),
            1u);
  // One word in about forty is different: about 97%, a match at 90% but not at 100%.
  const std::string edited = "Hello friend, here is this week's roundup of the best deals in our store. Garden tools are "
                             "thirty percent off, and every order over fifty dollars ships free until Sunday night. Read more ";
  const std::vector<email_cleaner::EmailMessage> pair = {
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Deals", newsletter + "and more text to make it longer for phrases"),
    makeMessage("second", "other", "2026-01-02T10:00:00Z", "Deals", edited + "and more text to make it longer for phrases"),
  };
  EXPECT_EQ(DuplicateFinder("master", nullptr, 90).findDuplicates(pair).size(), 1u);
  EXPECT_TRUE(DuplicateFinder("master", nullptr, 100).findDuplicates(pair).empty());
}

TEST(DuplicateFinderTests, ReportsEachCopysMatchWithTheKeptCopy) {
  FakeContentJudge judge;
  judge.scoreToReturn = 93;
  const DuplicateFinder finder("master", &judge, 90);
  const auto actions = finder.findDuplicates({
    makeMessage("kept", "master", "2026-01-01T10:00:00Z", "Deals", newsletter + "https://shop.example/a?id=1"),
    makeMessage("similar", "other", "2026-01-02T10:00:00Z", "Deals", newsletter + "https://shop.example/a?id=2"),
    makeMessage("identical", "other", "2026-01-03T10:00:00Z", "Deals", newsletter + "https://shop.example/a?id=1"),
  });
  ASSERT_EQ(actions.size(), 2u);
  for (const auto& action : actions) {
    EXPECT_EQ(action.matchPercent, action.message.identifier == "identical" ? 100 : 93);
  }
}

TEST(DuplicateFinderTests, SmartMatchLevelSendsOnlyUncertainPairsToTheJudge) {
  const std::string base =
    "Hello friend, here is this week's roundup of the best deals in our store. Garden tools are twenty percent off, and "
    "every order over fifty dollars ships free until Sunday night. ";
  // About 97% the same word by word: a match without asking the judge.
  {
    FakeContentJudge judge;
    judge.scoreToReturn = 0;
    const DuplicateFinder finder("master", &judge, 90, 80);
    const auto actions = finder.findDuplicates({
      makeMessage("first", "master", "2026-01-01T10:00:00Z", "Deals", base + "Read more today"),
      makeMessage("second", "other", "2026-01-02T10:00:00Z", "Deals", base + "Read more now"),
    });
    EXPECT_TRUE(judge.scoreRequests.empty());
    EXPECT_EQ(actions.size(), 1u);
  }
  // Between the level and the threshold: the judge decides.
  {
    FakeContentJudge judge;
    judge.scoreToReturn = 95;
    const DuplicateFinder finder("master", &judge, 99, 80);
    const auto actions = finder.findDuplicates({
      makeMessage("first", "master", "2026-01-01T10:00:00Z", "Deals", base + "Read more today"),
      makeMessage("second", "other", "2026-01-02T10:00:00Z", "Deals", base + "Read more now please"),
    });
    EXPECT_EQ(judge.scoreRequests.size(), 1u);
    EXPECT_TRUE(actions.empty());  // 95% from the judge is below the 99% threshold.
  }
  // Below the level: no match, and the judge is not asked.
  {
    FakeContentJudge judge;
    judge.scoreToReturn = 100;
    const DuplicateFinder finder("master", &judge, 99, 98);
    const auto actions = finder.findDuplicates({
      makeMessage("first", "master", "2026-01-01T10:00:00Z", "Deals", base + "Read more today"),
      makeMessage("second", "other", "2026-01-02T10:00:00Z", "Deals", base + "Read more now please"),
    });
    EXPECT_TRUE(judge.scoreRequests.empty());
    EXPECT_TRUE(actions.empty());
  }
}
