#include <algorithm>

#include <gtest/gtest.h>

#include "email_cleaner/duplicate_finder.hpp"
#include "test_helpers.hpp"

using email_cleaner::CleanupReason;
using email_cleaner::DuplicateFinder;

namespace {

bool containsMessage(const std::vector<email_cleaner::CleanupAction>& actions, const std::string& identifier) {
  return std::any_of(actions.begin(), actions.end(), [&](const auto& action) {
    return action.message.identifier == identifier;
  });
}

}  // namespace

TEST(DuplicateFinderTests, KeepsMasterCopyWhenSameMessageIdentifierInSeveralAccounts) {
  const DuplicateFinder finder("master", std::chrono::minutes(10));
  const auto actions = finder.findDuplicates({
    makeMessage("a", "other", "2026-01-01T10:00:00Z", "Hi", "Body", "<id-1@example.com>"),
    makeMessage("b", "master", "2026-01-01T10:00:05Z", "Hi", "Body", "<id-1@example.com>"),
    makeMessage("c", "third", "2026-01-01T10:00:09Z", "Hi", "Body", "<id-1@example.com>"),
  });
  ASSERT_EQ(actions.size(), 2u);
  EXPECT_TRUE(containsMessage(actions, "a"));
  EXPECT_TRUE(containsMessage(actions, "c"));
  for (const auto& action : actions) {
    EXPECT_EQ(action.reason, CleanupReason::Duplicate);
    EXPECT_EQ(action.keptMessageIdentifier, "b");
    EXPECT_EQ(action.keptMessageAccountName, "master");
  }
}

TEST(DuplicateFinderTests, MessageIdentifierMatchIgnoresTimeWindow) {
  const DuplicateFinder finder("master", std::chrono::minutes(10));
  const auto actions = finder.findDuplicates({
    makeMessage("a", "master", "2026-01-01T10:00:00Z", "Hi", "Body", "<id-1@example.com>"),
    makeMessage("b", "other", "2026-01-03T10:00:00Z", "Hi", "Body", "<id-1@example.com>"),
  });
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions.front().message.identifier, "b");
}

TEST(DuplicateFinderTests, KeepsOldestWhenNoCopyIsInMaster) {
  const DuplicateFinder finder("master", std::chrono::minutes(10));
  const auto actions = finder.findDuplicates({
    makeMessage("later", "one", "2026-01-01T10:05:00Z"),
    makeMessage("earliest", "two", "2026-01-01T10:00:00Z"),
  });
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions.front().message.identifier, "later");
  EXPECT_EQ(actions.front().keptMessageIdentifier, "earliest");
}

TEST(DuplicateFinderTests, FindsDuplicatesWithinSameAccount) {
  const DuplicateFinder finder("master", std::chrono::minutes(10));
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z"),
    makeMessage("second", "master", "2026-01-01T10:01:00Z"),
  });
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions.front().message.identifier, "second");
}

TEST(DuplicateFinderTests, ContentMatchIgnoresCaseAndWhitespace) {
  const DuplicateFinder finder("master", std::chrono::minutes(10));
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Weekly  Update", "Hello\r\n there"),
    makeMessage("second", "other", "2026-01-01T10:01:00Z", "weekly update", "hello there"),
  });
  EXPECT_EQ(actions.size(), 1u);
}

TEST(DuplicateFinderTests, SameContentOutsideTimeWindowIsNotDuplicate) {
  const DuplicateFinder finder("master", std::chrono::minutes(10));
  const auto actions = finder.findDuplicates({
    makeMessage("monday", "master", "2026-01-05T10:00:00Z"),
    makeMessage("tuesday", "master", "2026-01-06T10:00:00Z"),
  });
  EXPECT_TRUE(actions.empty());
}

TEST(DuplicateFinderTests, DifferentBodiesAreNotDuplicates) {
  const DuplicateFinder finder("master", std::chrono::minutes(10));
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Receipt", "Order 1"),
    makeMessage("second", "other", "2026-01-01T10:00:00Z", "Receipt", "Order 2"),
  });
  EXPECT_TRUE(actions.empty());
}

TEST(DuplicateFinderTests, DifferentSendersAreNotDuplicates) {
  const DuplicateFinder finder("master", std::chrono::minutes(10));
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "Hi", "Body", "", "alice@example.com"),
    makeMessage("second", "other", "2026-01-01T10:00:00Z", "Hi", "Body", "", "bob@example.com"),
  });
  EXPECT_TRUE(actions.empty());
}

TEST(DuplicateFinderTests, EmptyMessagesAreNotMatchedByContent) {
  const DuplicateFinder finder("master", std::chrono::minutes(10));
  const auto actions = finder.findDuplicates({
    makeMessage("first", "master", "2026-01-01T10:00:00Z", "", ""),
    makeMessage("second", "other", "2026-01-01T10:00:00Z", "", ""),
  });
  EXPECT_TRUE(actions.empty());
}
