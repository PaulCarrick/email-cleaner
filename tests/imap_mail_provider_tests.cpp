#include <deque>

#include <gtest/gtest.h>

#include "email_cleaner/imap_mail_provider.hpp"
#include "email_cleaner/text_utilities.hpp"
#include "test_helpers.hpp"

namespace {

class FixedTokenSource : public email_cleaner::AccessTokenSource {
public:
  std::string accessToken(bool) override { return "token"; }
};

using Step = ScriptedTransport::Step;

std::deque<Step> signInSteps() {
  const std::string authentication =
    email_cleaner::encodeBase64(std::string("user=me@outlook.com\x01") + "auth=Bearer token\x01\x01");
  return {
    {"", "* OK IMAP4rev1 ready\r\n"},
    {"A0001 CAPABILITY", "* CAPABILITY IMAP4rev1 AUTH=XOAUTH2 SASL-IR\r\nA0001 OK done\r\n"},
    {"A0002 AUTHENTICATE XOAUTH2 " + authentication, "A0002 OK authenticated\r\n"},
    {"A0003 CAPABILITY", "* CAPABILITY IMAP4rev1 UIDPLUS MOVE\r\nA0003 OK done\r\n"},
  };
}

struct ProviderFixture {
  email_cleaner::AccountSettings account{"main", "me@outlook.com", "outlook", nlohmann::json::object()};
  FixedTokenSource tokenSource;
  std::deque<Step> steps;
  email_cleaner::ImapMailProvider provider{account, {"imap.example.com", 993}, tokenSource,
                                           [this] { return std::make_unique<ScriptedTransport>(&steps); }};
};

}  // namespace

TEST(ImapMailProviderTests, ListsFoldersAndReadsMessages) {
  ProviderFixture fixture;
  fixture.steps = signInSteps();
  const std::string header = "Message-ID: <m1@example.com>\r\nSubject: Hi\r\nFrom: A <a@example.com>\r\n\r\n";
  const std::string body = "Body text\r\n";
  for (const auto& step : std::deque<Step>{
         {"A0004 LIST \"\" \"*\"",
          "* LIST (\\HasNoChildren) \"/\" INBOX\r\n* LIST (\\HasChildren) \"/\" Work\r\n"
          "* LIST (\\HasNoChildren) \"/\" \"Work/Receipts\"\r\n* LIST (\\Trash) \"/\" \"Deleted Items\"\r\n"
          "* LIST (\\Noselect) \"/\" Hidden\r\nA0004 OK done\r\n"},
         {"A0005 EXAMINE \"Work/Receipts\"",
          "* 1 EXISTS\r\n* OK [UIDVALIDITY 99] valid\r\nA0005 OK [READ-ONLY] done\r\n"},
         {"A0006 UID SEARCH ALL", "* SEARCH 7\r\nA0006 OK done\r\n"},
         {"A0007 UID FETCH 7 (UID FLAGS INTERNALDATE BODY.PEEK[HEADER] BODY.PEEK[TEXT]<0.65536>)",
          "* 1 FETCH (UID 7 FLAGS (\\Seen) INTERNALDATE \"01-Jan-2026 10:00:00 +0000\" BODY[HEADER] {" +
            std::to_string(header.size()) + "}\r\n" + header + " BODY[TEXT]<0> {" + std::to_string(body.size()) +
            "}\r\n" + body + ")\r\nA0007 OK done\r\n"},
       }) {
    fixture.steps.push_back(step);
  }

  EXPECT_EQ(fixture.provider.connect(), "me@outlook.com");
  const auto folders = fixture.provider.listFolders();
  ASSERT_EQ(folders.size(), 4u);
  EXPECT_EQ(folders[2].topLevelName, "Work");
  EXPECT_EQ(folders[3].specialUse, "\\Trash");

  const auto messages = fixture.provider.listMessages(folders[2]);
  ASSERT_EQ(messages.size(), 1u);
  EXPECT_EQ(messages[0].subject, "Hi");
  EXPECT_EQ(messages[0].senderAddress, "a@example.com");
  EXPECT_EQ(messages[0].bodyText, "Body text\r\n");
  EXPECT_EQ(messages[0].internetMessageIdentifier, "<m1@example.com>");
  EXPECT_TRUE(messages[0].isRead);
  EXPECT_EQ(messages[0].identifier, "99:7:Work/Receipts");
  EXPECT_EQ(messages[0].folderPath, "Work/Receipts");
  EXPECT_TRUE(fixture.steps.empty());
}

TEST(ImapMailProviderTests, MovesMessageAndUsesCopyUniqueIdentifier) {
  ProviderFixture fixture;
  fixture.steps = signInSteps();
  const std::string header = "Message-ID: <m1@example.com>\r\n\r\n";
  for (const auto& step : std::deque<Step>{
         {"A0004 SELECT \"INBOX\"", "* OK [UIDVALIDITY 5] ok\r\nA0004 OK [READ-WRITE] done\r\n"},
         {"A0005 UID FETCH 3 (UID BODY.PEEK[HEADER.FIELDS (MESSAGE-ID)])",
          "* 1 FETCH (UID 3 BODY[HEADER.FIELDS (MESSAGE-ID)] {" + std::to_string(header.size()) + "}\r\n" + header +
            ")\r\nA0005 OK done\r\n"},
         {"A0006 UID MOVE 3 \"Duplicates\"",
          "* OK [COPYUID 77 3 120] moved\r\n* 1 EXPUNGE\r\nA0006 OK done\r\n"},
       }) {
    fixture.steps.push_back(step);
  }
  fixture.provider.connect();
  const auto newIdentifier =
    fixture.provider.moveMessage("5:3:INBOX", {"Duplicates", "Duplicates", "Duplicates", ""});
  EXPECT_EQ(newIdentifier, "77:120:Duplicates");
  EXPECT_TRUE(fixture.steps.empty());
}

TEST(ImapMailProviderTests, AppendsRawMessageWithFlagsAndDate) {
  ProviderFixture fixture;
  fixture.steps = signInSteps();
  // The script cannot tell an empty client line from a server-only step, so the message has no blank line.
  const std::string raw = "Subject: x\r\nbody";
  for (const auto& step : std::deque<Step>{
         {"A0004 APPEND \"Duplicates\" (\\Seen) \"01-Jan-2026 10:00:00 +0000\" {" + std::to_string(raw.size()) + "}",
          "+ go ahead\r\n"},
         {"Subject: x", ""},
         {"body", "A0004 OK [APPENDUID 9 33] appended\r\n"},
       }) {
    fixture.steps.push_back(step);
  }
  fixture.provider.connect();
  const auto identifier = fixture.provider.importRawMessage({"Duplicates", "Duplicates", "Duplicates", ""}, raw, true,
                                                            email_cleaner::parseIsoTimestamp("2026-01-01T10:00:00Z"));
  EXPECT_EQ(identifier, "9:33:Duplicates");
}

TEST(ImapMailProviderTests, RejectsMoveWhenFolderWasRebuilt) {
  ProviderFixture fixture;
  fixture.steps = signInSteps();
  fixture.steps.push_back({"A0004 SELECT \"INBOX\"", "* OK [UIDVALIDITY 6] ok\r\nA0004 OK done\r\n"});
  fixture.provider.connect();
  EXPECT_THROW(fixture.provider.moveMessage("5:3:INBOX", {"Duplicates", "Duplicates", "Duplicates", ""}),
               std::runtime_error);
}
