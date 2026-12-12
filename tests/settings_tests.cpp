#include <algorithm>
#include <stdexcept>

#include <gtest/gtest.h>

#include "email_cleaner/mailbox_cleaner.hpp"
#include "email_cleaner/settings.hpp"
#include "test_helpers.hpp"

namespace {

const char* validSettings = R"({
  "masterAccount": "primary",
  "accounts": [
    {"name": "primary", "emailAddress": "one@outlook.com"},
    {"name": "secondary", "emailAddress": "two@hotmail.com"}
  ],
  "microsoft": {"applicationClientIdentifier": "client"},
  "verificationCodeMaximumAgeDays": 14,
  "gemini": {"enabled": true, "model": "some-model"}
})";

bool contains(const std::vector<std::string>& values, const std::string& value) {
  return std::find(values.begin(), values.end(), value) != values.end();
}

}  // namespace

TEST(SettingsTests, ParsesValidSettingsAndAppliesDefaults) {
  const auto settings = email_cleaner::parseSettings(validSettings);
  EXPECT_EQ(settings.masterAccount, "primary");
  EXPECT_EQ(settings.accounts.size(), 2u);
  EXPECT_EQ(settings.accounts.front().provider, "outlook");
  EXPECT_EQ(settings.verificationCodeMaximumAgeDays, 14);
  EXPECT_EQ(settings.duplicatesFolderName, "Cleanup");
  EXPECT_TRUE(settings.gemini.enabled);
  EXPECT_EQ(settings.gemini.model, "some-model");
  EXPECT_TRUE(contains(settings.excludedFolders, "Cleanup"));
  EXPECT_TRUE(contains(settings.excludedFolders, "\\Junk"));
  EXPECT_FALSE(settings.verificationPhrases.empty());
}

TEST(SettingsTests, RejectsMasterAccountThatIsNotConfigured) {
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "masterAccount": "missing",
    "microsoft": {"applicationClientIdentifier": "client"},
    "accounts": [{"name": "primary", "emailAddress": "one@outlook.com"}]
  })"),
               std::runtime_error);
}

TEST(SettingsTests, RejectsRepeatedAccountNames) {
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "masterAccount": "primary",
    "microsoft": {"applicationClientIdentifier": "client"},
    "accounts": [{"name": "primary", "emailAddress": "a@b.c"}, {"name": "primary", "emailAddress": "d@e.f"}]
  })"),
               std::runtime_error);
}

TEST(SettingsTests, OutlookAccountsNeedMicrosoftApplication) {
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "masterAccount": "primary",
    "accounts": [{"name": "primary", "emailAddress": "one@outlook.com"}]
  })"),
               std::runtime_error);
}

TEST(SettingsTests, ImapAccountsNeedHostAndNoPassword) {
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "masterAccount": "icloud",
    "accounts": [{"name": "icloud", "emailAddress": "me@icloud.com", "provider": "imap"}]
  })"),
               std::runtime_error);
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "masterAccount": "icloud",
    "accounts": [{"name": "icloud", "emailAddress": "me@icloud.com", "provider": "imap",
                  "providerSettings": {"host": "imap.mail.me.com", "password": "oops"}}]
  })"),
               std::runtime_error);
  const auto settings = email_cleaner::parseSettings(R"({
    "masterAccount": "icloud",
    "accounts": [{"name": "icloud", "emailAddress": "me@icloud.com", "provider": "imap",
                  "providerSettings": {"host": "imap.mail.me.com", "userName": "me"}}]
  })");
  EXPECT_EQ(settings.accounts.front().providerSettings.at("userName"), "me");
}

TEST(SettingsTests, GmailAccountsCanNameTheirOwnGoogleClient) {
  const auto settings = email_cleaner::parseSettings(R"({
    "masterAccount": "g",
    "google": {"applicationClientIdentifier": "id.apps.googleusercontent.com"},
    "accounts": [{"name": "g", "emailAddress": "me@gmail.com", "provider": "gmail"}]
  })");
  EXPECT_EQ(settings.google.applicationClientIdentifier, "id.apps.googleusercontent.com");
}

TEST(SettingsTests, RejectsUnknownProvider) {
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "masterAccount": "a",
    "accounts": [{"name": "a", "emailAddress": "a@b.c", "provider": "carrier-pigeon"}]
  })"),
               std::runtime_error);
}

TEST(SettingsTests, RejectsGmailWithAnAppPassword) {
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "masterAccount": "g",
    "accounts": [{"name": "g", "emailAddress": "me@gmail.com", "provider": "imap",
                  "providerSettings": {"host": "imap.gmail.com"}}]
  })"),
               std::runtime_error);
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

TEST(MailboxCleanerTests, ExcludesFoldersByNamePathOrSpecialUse) {
  const std::vector<std::string> excluded = {"\\Junk", "Deleted Items", "Archive/Old"};
  EXPECT_TRUE(email_cleaner::MailboxCleaner::isExcludedFolder({"Bulk", "Bulk", "Bulk", "\\Junk"}, excluded));
  EXPECT_TRUE(email_cleaner::MailboxCleaner::isExcludedFolder(
    {"Deleted Items/Sub", "Deleted Items/Sub", "Deleted Items", ""}, excluded));
  EXPECT_TRUE(
    email_cleaner::MailboxCleaner::isExcludedFolder({"Archive/Old", "Archive/Old", "Archive", ""}, excluded));
  EXPECT_FALSE(email_cleaner::MailboxCleaner::isExcludedFolder({"Sent", "Sent", "Sent", "\\Sent"}, excluded));
}

TEST(SettingsTests, ParsesAndChecksRules) {
  const auto settings = email_cleaner::parseSettings(R"({
    "masterAccount": "a",
    "accounts": [{"name": "a", "emailAddress": "a@b.c", "provider": "imap", "providerSettings": {"host": "h"}}],
    "rules": [{"name": "Deals", "conditions": [{"field": "sender", "value": "shop"}, {"field": "olderThanDays", "value": 30}],
               "action": "move", "folder": "Deals", "accounts": ["a"], "stopProcessing": false}]
  })");
  ASSERT_EQ(settings.rules.size(), 1u);
  EXPECT_EQ(settings.rules[0].conditions[1].value, "30");
  EXPECT_FALSE(settings.rules[0].stopProcessing);
  EXPECT_THROW(email_cleaner::parseSettings(R"({
    "masterAccount": "a",
    "accounts": [{"name": "a", "emailAddress": "a@b.c", "provider": "imap", "providerSettings": {"host": "h"}}],
    "rules": [{"name": "Everything", "conditions": [], "action": "delete"}]
  })"),
               std::runtime_error);
}

TEST(SettingsTests, ProtectedSendersMatchAddressesAndDomains) {
  const std::vector<std::string> protectedSenders = {"Boss@Work.example", "@bank.example", "family.example"};
  EXPECT_TRUE(email_cleaner::isProtectedSender("boss@work.example", protectedSenders));
  EXPECT_FALSE(email_cleaner::isProtectedSender("intern@work.example", protectedSenders));
  EXPECT_TRUE(email_cleaner::isProtectedSender("alerts@bank.example", protectedSenders));
  EXPECT_TRUE(email_cleaner::isProtectedSender("news@mail.bank.example", protectedSenders));
  EXPECT_TRUE(email_cleaner::isProtectedSender("mom@family.example", protectedSenders));
  EXPECT_FALSE(email_cleaner::isProtectedSender("someone@notfamily.example", protectedSenders));
}

TEST(SettingsTests, SmartMatchLevelMustBeBelowTheThreshold) {
  const char* base = R"({"masterAccount": "a", "matchThreshold": 90,
    "accounts": [{"name": "a", "emailAddress": "a@b.c", "provider": "imap", "providerSettings": {"host": "h"}}],
    "gemini": {"smartMatchLevel": %LEVEL%}})";
  const auto withLevel = [&](const std::string& level) {
    std::string text = base;
    text.replace(text.find("%LEVEL%"), 7, level);
    return text;
  };
  EXPECT_EQ(email_cleaner::parseSettings(withLevel("80")).gemini.smartMatchLevel, 80);
  EXPECT_EQ(email_cleaner::parseSettings(withLevel("null")).gemini.smartMatchLevel, 0);
  EXPECT_THROW(email_cleaner::parseSettings(withLevel("95")), std::runtime_error);
}
