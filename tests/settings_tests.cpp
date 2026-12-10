#include <algorithm>
#include <stdexcept>

#include <gtest/gtest.h>

#include "email_cleaner/mailbox_cleaner.hpp"
#include "email_cleaner/settings.hpp"
#include "test_helpers.hpp"

namespace {

const char* validSettings = R"({
  "applicationClientIdentifier": "client",
  "masterAccount": "primary",
  "accounts": [{"name": "primary"}, {"name": "secondary"}],
  "verificationCodeMaximumAgeDays": 14,
  "excludedFolders": ["Sent Items"]
})";

}  // namespace

TEST(SettingsTests, ParsesValidSettingsAndAppliesDefaults) {
  const auto settings = email_cleaner::parseSettings(validSettings);
  EXPECT_EQ(settings.masterAccount, "primary");
  EXPECT_EQ(settings.accounts.size(), 2u);
  EXPECT_EQ(settings.verificationCodeMaximumAgeDays, 14);
  EXPECT_EQ(settings.duplicateTimeWindowMinutes, 10);
  EXPECT_EQ(settings.duplicatesFolderName, "Duplicates");
  EXPECT_TRUE(std::find(settings.excludedFolders.begin(), settings.excludedFolders.end(), "Duplicates") !=
              settings.excludedFolders.end());
}

TEST(SettingsTests, RejectsMasterAccountThatIsNotConfigured) {
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "applicationClientIdentifier": "client",
    "masterAccount": "missing",
    "accounts": [{"name": "primary"}]
  })"), std::runtime_error);
}

TEST(SettingsTests, RejectsRepeatedAccountNames) {
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "applicationClientIdentifier": "client",
    "masterAccount": "primary",
    "accounts": [{"name": "primary"}, {"name": "primary"}]
  })"), std::runtime_error);
}

TEST(SettingsTests, RejectsMalformedJson) {
  EXPECT_THROW(email_cleaner::parseSettings("{ not json"), std::runtime_error);
}

TEST(SettingsTests, ExpandsHomeDirectory) {
  const auto expanded = email_cleaner::expandHomeDirectory("~/folder/file.json");
  EXPECT_EQ(expanded.filename(), "file.json");
  EXPECT_NE(expanded.string().front(), '~');
}

TEST(MailboxCleanerTests, MergeActionsListsEachMessageOnce) {
  const auto message = makeMessage("same", "master", "2026-01-01T00:00:00Z");
  const auto merged = email_cleaner::MailboxCleaner::mergeActions(
    {{message, email_cleaner::CleanupReason::Duplicate, "master", "other"}},
    {{message, email_cleaner::CleanupReason::OldVerificationCode, {}, {}}});
  ASSERT_EQ(merged.size(), 1u);
  EXPECT_EQ(merged.front().reason, email_cleaner::CleanupReason::Duplicate);
}
