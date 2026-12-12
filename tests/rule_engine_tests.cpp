#include <filesystem>

#include <gtest/gtest.h>

#include "email_cleaner/message_mover.hpp"
#include "email_cleaner/mime_parser.hpp"
#include "email_cleaner/rule_engine.hpp"
#include "test_helpers.hpp"

using email_cleaner::MailRule;
using email_cleaner::RuleEngine;

namespace {

const auto now = email_cleaner::parseIsoTimestamp("2026-12-10T12:00:00Z");

MailRule makeRule(const std::string& name, std::vector<email_cleaner::RuleCondition> conditions,
                  const std::string& action = "junk", bool stopProcessing = true) {
  MailRule rule;
  rule.name = name;
  rule.conditions = std::move(conditions);
  rule.action = action;
  rule.folder = action == "move" ? "Receipts" : "";
  rule.stopProcessing = stopProcessing;
  return rule;
}

}  // namespace

TEST(RuleEngineTests, AllConditionsMustMatchAndValuesAreAnyOf) {
  auto message = makeMessage("1", "master", "2026-11-01T10:00:00Z", "Your Weekly DEALS", "Body", "news@shop.example");
  message.senderName = "Shop Deals";
  message.recipients = "Paul <paul@example.com>";
  const RuleEngine engine({}, now);
  EXPECT_TRUE(engine.matches(makeRule("a", {{"sender", "shop.example"}, {"subject", "invoice, deals"}}), message));
  EXPECT_TRUE(engine.matches(makeRule("b", {{"sender", "shop deals"}}), message));
  EXPECT_TRUE(engine.matches(makeRule("c", {{"recipient", "paul@example.com"}, {"olderThanDays", "30"}}), message));
  EXPECT_FALSE(engine.matches(makeRule("d", {{"olderThanDays", "60"}}), message));
  EXPECT_FALSE(engine.matches(makeRule("e", {{"sender", "shop.example"}, {"subject", "invoice"}}), message));
  EXPECT_FALSE(engine.matches(makeRule("f", {{"hasAttachments", "true"}}), message));
  auto disabled = makeRule("g", {{"sender", "shop"}});
  disabled.enabled = false;
  EXPECT_FALSE(engine.matches(disabled, message));
  auto otherAccount = makeRule("h", {{"sender", "shop"}});
  otherAccount.accounts = {"other"};
  EXPECT_FALSE(engine.matches(otherAccount, message));
}

TEST(RuleEngineTests, OrderAndStopProcessingDecideTheAction) {
  const auto message = makeMessage("1", "master", "2026-11-01T10:00:00Z", "Deals", "Body", "news@shop.example");
  const RuleEngine stopping({makeRule("first", {{"sender", "shop"}}, "archive"), makeRule("second", {{"sender", "shop"}}, "junk")}, now);
  auto actions = stopping.apply({message});
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions[0].ruleName, "first");

  const RuleEngine continuing({makeRule("first", {{"sender", "shop"}}, "archive", false),
                               makeRule("second", {{"sender", "shop"}}, "junk")},
                              now);
  actions = continuing.apply({message});
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions[0].ruleName, "second");
}

TEST(RuleEngineTests, RulesWinOverDuplicates) {
  const auto message = makeMessage("1", "master", "2026-11-01T10:00:00Z");
  const auto other = makeMessage("2", "master", "2026-11-01T10:00:00Z");
  email_cleaner::CleanupAction ruleAction;
  ruleAction.message = message;
  ruleAction.reason = email_cleaner::CleanupReason::Rule;
  const auto combined = email_cleaner::giveRulesPriority(
    {ruleAction}, {{message, email_cleaner::CleanupReason::Duplicate, "master", "x"},
                   {other, email_cleaner::CleanupReason::Duplicate, "master", "x"}});
  ASSERT_EQ(combined.size(), 2u);
  EXPECT_EQ(combined[0].reason, email_cleaner::CleanupReason::Rule);
  EXPECT_EQ(combined[1].message.identifier, "2");
}

TEST(RuleEngineTests, RuleActionsMoveWithinTheAccountAndCanBeMovedBack) {
  FakeMailProvider master("master");
  const auto journalPath = std::filesystem::temp_directory_path() / "email-cleaner-rule-journal.jsonl";
  std::filesystem::remove(journalPath);
  email_cleaner::MoveJournal journal(journalPath);
  email_cleaner::MessageMover mover({{"master", &master}}, "master", "Duplicates", journal, "run");
  for (const auto& [action, folder] : std::vector<std::pair<std::string, std::string>>{
         {"junk", "Junk"}, {"archive", "Archive"}, {"delete", "Deleted Items"}, {"move", "Receipts"}}) {
    const auto identifier = master.addMessage("INBOX", "raw");
    auto message = makeMessage(identifier, "master", "2026-11-01T10:00:00Z");
    message.folderIdentifier = "INBOX";
    email_cleaner::CleanupAction cleanup;
    cleanup.message = message;
    cleanup.reason = email_cleaner::CleanupReason::Rule;
    cleanup.ruleName = "rule " + action;
    cleanup.ruleAction = email_cleaner::parseRuleAction(action);
    cleanup.ruleFolder = "Receipts";
    mover.moveToDuplicates(cleanup);
    EXPECT_EQ(master.countIn(folder), 1u) << action;
  }
  EXPECT_EQ(master.countIn("Duplicates"), 0u);
  const auto pending = journal.pendingMoves("run");
  ASSERT_EQ(pending.size(), 4u);
  EXPECT_EQ(pending[0].reason, "rule \"rule junk\": junk");
  for (const auto& record : pending) {
    mover.restore(record);
  }
  EXPECT_EQ(master.countIn("INBOX"), 4u);
  std::filesystem::remove(journalPath);
}

TEST(RuleEngineTests, ParsesSenderNameRecipientsAndAttachments) {
  const auto email = email_cleaner::parseEmail(
    "From: \"Shop Deals\" <news@shop.example>\r\nTo: Paul <paul@example.com>\r\nCc: Virginia <v@example.com>\r\n"
    "Content-Type: multipart/mixed; boundary=b\r\n",
    "--b\r\nContent-Type: text/plain\r\n\r\nHello\r\n--b\r\nContent-Type: application/pdf\r\n"
    "Content-Disposition: attachment; filename=a.pdf\r\n\r\nJVBER\r\n--b--\r\n");
  EXPECT_EQ(email.senderName, "Shop Deals");
  EXPECT_NE(email.recipients.find("paul@example.com"), std::string::npos);
  EXPECT_NE(email.recipients.find("v@example.com"), std::string::npos);
  EXPECT_TRUE(email.hasAttachments);
}

TEST(RuleEngineTests, FlaggedCondition) {
  auto flagged = makeMessage("1", "master", "2026-11-01T10:00:00Z", "Keep", "Body");
  flagged.isFlagged = true;
  const auto plain = makeMessage("2", "master", "2026-11-01T10:00:00Z", "Plain", "Body");
  const RuleEngine engine({}, now);
  EXPECT_TRUE(engine.matches(makeRule("a", {{"flagged", "true"}}), flagged));
  EXPECT_FALSE(engine.matches(makeRule("b", {{"flagged", "true"}}), plain));
  EXPECT_TRUE(engine.matches(makeRule("c", {{"flagged", "false"}}), plain));
}
