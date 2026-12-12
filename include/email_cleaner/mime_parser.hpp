#pragma once

#include <map>
#include <string>
#include <string_view>

namespace email_cleaner {

// The parts of an email that cleaning needs, decoded to UTF-8 text.
struct ParsedEmail {
  std::string messageIdentifier;
  std::string subject;
  std::string senderAddress;
  std::string senderName;
  std::string recipients;
  // True when the message is multipart/mixed or a part is marked as an attachment.
  bool hasAttachments = false;
  // The readable body: the plain-text part when there is one, otherwise the HTML part as text.
  std::string bodyText;
};

// Parses a header section and a (possibly truncated) body section of an RFC 5322 message.
ParsedEmail parseEmail(std::string_view headerSection, std::string_view bodySection);

// Splits a raw message into its header section and body section at the first blank line.
std::pair<std::string_view, std::string_view> splitHeaderAndBody(std::string_view rawMessage);

// Unfolds a header section into lowercase names mapped to their first value.
std::map<std::string, std::string> parseHeaders(std::string_view headerSection);

// Decodes RFC 2047 encoded words such as "=?UTF-8?B?...?=".
std::string decodeEncodedWords(std::string_view text);

std::string decodeQuotedPrintable(std::string_view text, bool underscoreIsSpace);

// Converts text in the named character set to UTF-8, returning it unchanged when unknown.
std::string convertToUtf8(std::string_view text, std::string_view charset);

// Turns HTML into readable text: drops tags, scripts and styles and decodes common entities.
std::string htmlToText(std::string_view html);

}  // namespace email_cleaner
