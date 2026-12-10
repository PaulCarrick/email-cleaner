#include <gtest/gtest.h>

#include "email_cleaner/mime_parser.hpp"

using email_cleaner::parseEmail;

TEST(MimeParserTests, ReadsHeadersAndPlainBody) {
  const auto email = parseEmail(
    "Message-ID: <abc@example.com>\r\nSubject: Hello\r\n there\r\nFrom: \"Shop\" <Deals@Shop.example>\r\n",
    "Plain body\r\n");
  EXPECT_EQ(email.messageIdentifier, "<abc@example.com>");
  EXPECT_EQ(email.subject, "Hello there");
  EXPECT_EQ(email.senderAddress, "deals@shop.example");
  EXPECT_EQ(email.bodyText, "Plain body\r\n");
}

TEST(MimeParserTests, DecodesEncodedWordSubjects) {
  EXPECT_EQ(email_cleaner::decodeEncodedWords("=?UTF-8?B?SGVsbG8=?= =?UTF-8?Q?_w=C3=B6rld?="), "Hello wörld");
  EXPECT_EQ(email_cleaner::decodeEncodedWords("=?ISO-8859-1?Q?caf=E9?="), "café");
}

TEST(MimeParserTests, PrefersPlainPartInMultipartAlternative) {
  const auto email = parseEmail("Content-Type: multipart/alternative; boundary=\"XYZ\"\r\n",
                                "--XYZ\r\nContent-Type: text/html\r\n\r\n<p>HTML</p>\r\n"
                                "--XYZ\r\nContent-Type: text/plain; charset=utf-8\r\n"
                                "Content-Transfer-Encoding: quoted-printable\r\n\r\nCaf=C3=A9 =\r\nsoft\r\n--XYZ--\r\n");
  EXPECT_EQ(email.bodyText, "Café soft\r\n");
}

TEST(MimeParserTests, FallsBackToHtmlAndSkipsAttachments) {
  const auto email = parseEmail("Content-Type: multipart/mixed; boundary=b1\r\n",
                                "--b1\r\nContent-Type: text/html\r\nContent-Transfer-Encoding: base64\r\n\r\n"
                                "PHN0eWxlPnB7fTwvc3R5bGU+PGI+SGk8L2I+ICZhbXA7IGJ5ZQ==\r\n"
                                "--b1\r\nContent-Type: text/plain\r\nContent-Disposition: attachment\r\n\r\nfile\r\n"
                                "--b1--\r\n");
  EXPECT_NE(email.bodyText.find("Hi"), std::string::npos);
  EXPECT_NE(email.bodyText.find("& bye"), std::string::npos);
  EXPECT_EQ(email.bodyText.find("p{}"), std::string::npos);
  EXPECT_EQ(email.bodyText.find("file"), std::string::npos);
}

TEST(MimeParserTests, TruncatedBodyDoesNotCrash) {
  const auto email = parseEmail("Content-Type: multipart/mixed; boundary=b1\r\n",
                                "--b1\r\nContent-Type: text/plain\r\n\r\nstart of te");
  EXPECT_EQ(email.bodyText, "start of te");
}
