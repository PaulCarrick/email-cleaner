#include <gtest/gtest.h>

#include "email_cleaner/imap_protocol.hpp"
#include "email_cleaner/time_utilities.hpp"

using email_cleaner::ImapValue;

TEST(ImapProtocolTests, ParsesFetchResponseWithLiteralsAndBracketedNames) {
  const std::string response =
    "* 3 FETCH (UID 45 FLAGS (\\Seen) BODY[HEADER.FIELDS (MESSAGE-ID)] {5}\r\nab)cd BODY[TEXT]<0> NIL)";
  const auto values = email_cleaner::parseImapValues(response);
  ASSERT_EQ(values.size(), 4u);
  EXPECT_TRUE(values[2].isAtom("fetch"));
  const auto& items = values[3].items;
  ASSERT_EQ(items.size(), 8u);
  EXPECT_EQ(items[1].text, "45");
  EXPECT_EQ(items[3].items.front().text, "\\Seen");
  EXPECT_EQ(items[4].text, "BODY[HEADER.FIELDS (MESSAGE-ID)]");
  EXPECT_EQ(items[5].text, "ab)cd");
  EXPECT_EQ(items[7].kind, ImapValue::Kind::Nil);
}

TEST(ImapProtocolTests, ParsesListResponseWithQuotedName) {
  const auto values = email_cleaner::parseImapValues(R"(* LIST (\HasNoChildren \Trash) "/" "Deleted \"Items\"")");
  ASSERT_EQ(values.size(), 5u);
  EXPECT_EQ(values[2].items.size(), 2u);
  EXPECT_EQ(values[4].text, "Deleted \"Items\"");
}

TEST(ImapProtocolTests, QuotesStrings) {
  EXPECT_EQ(email_cleaner::quoteImapString(R"(a"b\c)"), R"("a\"b\\c")");
}

TEST(ImapProtocolTests, FindsResponseCodes) {
  EXPECT_EQ(email_cleaner::findResponseCode("[COPYUID 38505 304 3956] Done", "COPYUID"), "38505 304 3956");
  EXPECT_FALSE(email_cleaner::findResponseCode("Done", "COPYUID").has_value());
}

TEST(ImapProtocolTests, ParsesAndFormatsInternalDates) {
  const auto time = email_cleaner::parseInternalDate("17-Jul-1996 02:44:25 -0700");
  EXPECT_EQ(email_cleaner::formatIsoTimestamp(time), "1996-07-17T09:44:25Z");
  EXPECT_EQ(email_cleaner::formatInternalDate(time), "17-Jul-1996 09:44:25 +0000");
  EXPECT_EQ(email_cleaner::parseInternalDate(" 1-Feb-2026 00:00:00 +0100"),
            email_cleaner::parseIsoTimestamp("2026-01-31T23:00:00Z"));
}

TEST(ImapProtocolTests, MessageReferenceRoundTripsMailboxWithColons) {
  const email_cleaner::ImapMessageReference reference{"Work:Projects/A", 7, 42};
  const auto decoded = email_cleaner::ImapMessageReference::decode(reference.encode());
  EXPECT_EQ(decoded.mailbox, "Work:Projects/A");
  EXPECT_EQ(decoded.uniqueIdentifierValidity, 7u);
  EXPECT_EQ(decoded.uniqueIdentifier, 42u);
}
