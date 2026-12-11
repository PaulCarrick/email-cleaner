#include <filesystem>

#include <gtest/gtest.h>

#include "email_cleaner/cleanup_preview.hpp"
#include "test_helpers.hpp"

namespace {

email_cleaner::Settings previewSettings() {
  email_cleaner::Settings settings;
  settings.masterAccount = "master";
  settings.accounts = {{"master", "paul.j.carrick@gmail.com", "imap", {}}, {"other", "paul@freestudy.bible", "imap", {}}};
  return settings;
}

}  // namespace

TEST(CleanupPreviewTests, FirstBodyLinesSkipsBlankLinesAndStopsAtCount) {
  const auto lines = email_cleaner::firstBodyLines("\r\n  Hi Paul,\r\n\r\nThis is Paul.\nEnd of test.\nfour\nfive", 4);
  const std::vector<std::string> expected = {"Hi Paul,", "This is Paul.", "End of test.", "four"};
  EXPECT_EQ(lines, expected);
}

TEST(CleanupPreviewTests, GroupsDuplicatesWithKeptCopyFirstAndListsCodes) {
  auto kept = makeMessage("k", "master", "2026-01-01T10:00:00Z", "Test #1", "Hi Paul,\n\nThis is Paul. End of test.",
                          "paul@example.com");
  auto copy = makeMessage("c", "other", "2026-01-01T10:01:00Z", "Test #2", "Hi Paul,\n\nThis is Paul. End of test.",
                          "paulandvirginiacarrick@gmail.com");
  auto code = makeMessage("v", "other", "2025-01-01T10:00:00Z", "Your code", "123456", "noreply@bank.example");
  const std::vector<email_cleaner::CleanupAction> actions = {
    {copy, email_cleaner::CleanupReason::Duplicate, "master", "k"},
    {code, email_cleaner::CleanupReason::OldVerificationCode, {}, {}},
  };
  const auto preview = email_cleaner::buildPreview(actions, {kept, copy, code}, previewSettings());

  ASSERT_EQ(preview["duplicateGroups"].size(), 1u);
  const auto& group = preview["duplicateGroups"][0];
  EXPECT_EQ(group["accounts"], nlohmann::json({"paul.j.carrick@gmail.com", "paul@freestudy.bible"}));
  EXPECT_EQ(group["bodyLines"], nlohmann::json({"Hi Paul,", "This is Paul. End of test."}));
  ASSERT_EQ(group["copies"].size(), 2u);
  EXPECT_TRUE(group["copies"][0]["kept"].get<bool>());
  EXPECT_EQ(group["copies"][0]["subject"], "Test #1");
  EXPECT_EQ(group["copies"][1]["sender"], "paulandvirginiacarrick@gmail.com");
  EXPECT_FALSE(group["copies"][1]["kept"].get<bool>());
  EXPECT_EQ(preview["verificationCodes"].size(), 1u);
  EXPECT_EQ(preview["moveCount"], 2);
}

TEST(CleanupPreviewTests, PlanRoundTripsTheActions) {
  const auto path = std::filesystem::temp_directory_path() / "email-cleaner-test-plan.json";
  auto message = makeMessage("5:9:INBOX", "other", "2026-01-01T10:00:00Z", "Subject", "Body", "a@example.com");
  message.isRead = true;
  email_cleaner::savePreviewPlan(path, {{message, email_cleaner::CleanupReason::Duplicate, "master", "k"}});
  const auto loaded = email_cleaner::loadPreviewPlan(path);
  ASSERT_EQ(loaded.size(), 1u);
  EXPECT_EQ(loaded[0].message.identifier, "5:9:INBOX");
  EXPECT_EQ(loaded[0].message.accountName, "other");
  EXPECT_EQ(loaded[0].message.receivedTime, message.receivedTime);
  EXPECT_TRUE(loaded[0].message.isRead);
  EXPECT_EQ(loaded[0].keptMessageIdentifier, "k");
  std::filesystem::remove(path);
  EXPECT_THROW(email_cleaner::loadPreviewPlan(path), std::runtime_error);
}
