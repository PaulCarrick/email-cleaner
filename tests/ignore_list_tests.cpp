#include <filesystem>

#include <gtest/gtest.h>

#include "email_cleaner/ignore_list.hpp"
#include "test_helpers.hpp"

namespace {

std::filesystem::path temporaryIgnorePath() {
  const auto path = std::filesystem::temp_directory_path() / "email-cleaner-test-ignored.json";
  std::filesystem::remove(path);
  return path;
}

email_cleaner::EmailMessage withMessageIdentifier(email_cleaner::EmailMessage message, const std::string& identifier) {
  message.internetMessageIdentifier = identifier;
  return message;
}

}  // namespace

TEST(IgnoreListTests, IgnoredGroupsAndCodesAreDroppedOnLaterRuns) {
  const auto path = temporaryIgnorePath();
  const auto kept = withMessageIdentifier(makeMessage("k", "master", "2026-01-01T10:00:00Z"), "<a@x>");
  const auto copy = withMessageIdentifier(makeMessage("c", "other", "2026-01-01T10:01:00Z"), "<b@x>");
  const auto otherCopy = withMessageIdentifier(makeMessage("d", "other", "2026-01-01T10:02:00Z"), "<c@x>");
  const auto code = withMessageIdentifier(makeMessage("v", "other", "2025-01-01T10:00:00Z", "Code"), "<v@x>");
  {
    email_cleaner::IgnoreList list(path);
    list.ignore("duplicate", {email_cleaner::messageIdentityKey(kept), email_cleaner::messageIdentityKey(copy)});
    list.ignore("verificationCode", {email_cleaner::messageIdentityKey(code)});
  }
  // A later run, with message identifiers that changed after moves.
  email_cleaner::IgnoreList reloaded(path);
  const std::vector<email_cleaner::CleanupAction> actions = {
    {copy, email_cleaner::CleanupReason::Duplicate, "master", "k"},
    {otherCopy, email_cleaner::CleanupReason::Duplicate, "master", "k"},
    {code, email_cleaner::CleanupReason::OldVerificationCode, {}, {}},
  };
  const auto remaining = reloaded.removeIgnored(actions, {kept, copy, otherCopy, code});
  ASSERT_EQ(remaining.size(), 1u);
  EXPECT_EQ(remaining[0].message.identifier, "d");

  reloaded.stopIgnoring("verificationCode", {email_cleaner::messageIdentityKey(code)});
  EXPECT_FALSE(email_cleaner::IgnoreList(path).isIgnoredCode(email_cleaner::messageIdentityKey(code)));
  std::filesystem::remove(path);
}

TEST(IgnoreListTests, IdentityUsesAccountAndMessageIdentifier) {
  const auto first = withMessageIdentifier(makeMessage("1", "a", "2026-01-01T10:00:00Z"), "<same@x>");
  const auto moved = withMessageIdentifier(makeMessage("99", "a", "2026-01-01T10:00:00Z"), "<same@x>");
  const auto otherAccount = withMessageIdentifier(makeMessage("1", "b", "2026-01-01T10:00:00Z"), "<same@x>");
  EXPECT_EQ(email_cleaner::messageIdentityKey(first), email_cleaner::messageIdentityKey(moved));
  EXPECT_NE(email_cleaner::messageIdentityKey(first), email_cleaner::messageIdentityKey(otherAccount));
}
