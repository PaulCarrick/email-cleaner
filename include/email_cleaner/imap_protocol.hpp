#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace email_cleaner {

// One parsed IMAP data item: an atom, a string (quoted or literal), NIL, or a parenthesized list.
struct ImapValue {
  enum class Kind { Atom, String, Nil, List };

  Kind kind = Kind::Atom;
  std::string text;
  std::vector<ImapValue> items;

  bool isAtom(std::string_view expected) const;
};

// Parses a whole response, including literals in the form "{size}\r\n<bytes>".
// Atoms keep bracketed sections intact, so "BODY[HEADER.FIELDS (MESSAGE-ID)]" is one atom.
std::vector<ImapValue> parseImapValues(std::string_view text);

// Quotes a string for use as an IMAP astring.
std::string quoteImapString(std::string_view text);

// Finds a bracketed response code such as "[COPYUID 1 2 3]" and returns the text after its name.
std::optional<std::string> findResponseCode(std::string_view text, std::string_view codeName);

// Parses an IMAP INTERNALDATE such as "17-Jul-1996 02:44:25 -0700" into UTC.
std::chrono::sys_seconds parseInternalDate(std::string_view text);
std::string formatInternalDate(std::chrono::sys_seconds time);

// Identifies one message on an IMAP server across sessions.
struct ImapMessageReference {
  std::string mailbox;
  std::uint32_t uniqueIdentifierValidity = 0;
  std::uint32_t uniqueIdentifier = 0;

  std::string encode() const;
  static ImapMessageReference decode(const std::string& encoded);
};

}  // namespace email_cleaner
