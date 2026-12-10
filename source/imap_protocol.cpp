#include "email_cleaner/imap_protocol.hpp"

#include <array>
#include <cctype>
#include <cstdio>
#include <stdexcept>

#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

namespace {

class ImapParser {
public:
  explicit ImapParser(std::string_view text) : text(text) {}

  std::vector<ImapValue> parseAll() {
    std::vector<ImapValue> values;
    skipSpaces();
    while (position < text.size()) {
      if (text[position] == ')') {
        throw std::runtime_error("Unbalanced ')' in IMAP response");
      }
      values.push_back(parseValue());
      skipSpaces();
    }
    return values;
  }

private:
  void skipSpaces() {
    while (position < text.size() && (text[position] == ' ' || text[position] == '\r' || text[position] == '\n')) {
      ++position;
    }
  }

  ImapValue parseValue() {
    const char character = text[position];
    if (character == '(') {
      return parseList();
    }
    if (character == '"') {
      return parseQuoted();
    }
    if (character == '{') {
      return parseLiteral();
    }
    return parseAtom();
  }

  ImapValue parseList() {
    ImapValue list;
    list.kind = ImapValue::Kind::List;
    ++position;
    skipSpaces();
    while (position < text.size() && text[position] != ')') {
      list.items.push_back(parseValue());
      skipSpaces();
    }
    if (position >= text.size()) {
      throw std::runtime_error("Unterminated list in IMAP response");
    }
    ++position;
    return list;
  }

  ImapValue parseQuoted() {
    ImapValue value;
    value.kind = ImapValue::Kind::String;
    ++position;
    while (position < text.size() && text[position] != '"') {
      if (text[position] == '\\' && position + 1 < text.size()) {
        ++position;
      }
      value.text.push_back(text[position]);
      ++position;
    }
    if (position >= text.size()) {
      throw std::runtime_error("Unterminated quoted string in IMAP response");
    }
    ++position;
    return value;
  }

  ImapValue parseLiteral() {
    const auto closing = text.find('}', position);
    if (closing == std::string_view::npos) {
      throw std::runtime_error("Malformed literal in IMAP response");
    }
    std::string sizeText(text.substr(position + 1, closing - position - 1));
    if (!sizeText.empty() && sizeText.back() == '+') {
      sizeText.pop_back();
    }
    const std::size_t size = std::stoull(sizeText);
    position = closing + 1;
    if (text.substr(position, 2) != "\r\n") {
      throw std::runtime_error("Literal size not followed by CRLF in IMAP response");
    }
    position += 2;
    if (position + size > text.size()) {
      throw std::runtime_error("Literal longer than IMAP response");
    }
    ImapValue value;
    value.kind = ImapValue::Kind::String;
    value.text = std::string(text.substr(position, size));
    position += size;
    return value;
  }

  ImapValue parseAtom() {
    ImapValue value;
    int bracketDepth = 0;
    while (position < text.size()) {
      const char character = text[position];
      if (bracketDepth == 0 && (character == ' ' || character == '(' || character == ')' || character == '\r' ||
                                character == '\n')) {
        break;
      }
      if (character == '[') {
        ++bracketDepth;
      } else if (character == ']' && bracketDepth > 0) {
        --bracketDepth;
      }
      value.text.push_back(character);
      ++position;
    }
    if (value.text.empty()) {
      throw std::runtime_error("Unexpected character in IMAP response");
    }
    value.kind = toLowerCase(value.text) == "nil" ? ImapValue::Kind::Nil : ImapValue::Kind::Atom;
    return value;
  }

  std::string_view text;
  std::size_t position = 0;
};

constexpr std::array<const char*, 12> monthNames = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

}  // namespace

bool ImapValue::isAtom(std::string_view expected) const {
  return kind == Kind::Atom && toLowerCase(text) == toLowerCase(expected);
}

std::vector<ImapValue> parseImapValues(std::string_view text) {
  return ImapParser(text).parseAll();
}

std::string quoteImapString(std::string_view text) {
  std::string quoted = "\"";
  for (const char character : text) {
    if (character == '"' || character == '\\') {
      quoted.push_back('\\');
    }
    quoted.push_back(character);
  }
  quoted.push_back('"');
  return quoted;
}

std::optional<std::string> findResponseCode(std::string_view text, std::string_view codeName) {
  const std::string lowerText = toLowerCase(text);
  const std::string marker = "[" + toLowerCase(codeName);
  const auto start = lowerText.find(marker);
  if (start == std::string::npos) {
    return std::nullopt;
  }
  const auto contentStart = start + marker.size();
  const auto end = text.find(']', contentStart);
  if (end == std::string_view::npos) {
    return std::nullopt;
  }
  std::string content(text.substr(contentStart, end - contentStart));
  const auto first = content.find_first_not_of(' ');
  return first == std::string::npos ? std::string() : content.substr(first);
}

std::chrono::sys_seconds parseInternalDate(std::string_view text) {
  int day = 0;
  char monthText[4] = {};
  int year = 0;
  int hour = 0;
  int minute = 0;
  int second = 0;
  char zoneSign = '+';
  int zoneValue = 0;
  const std::string copy(text);
  if (std::sscanf(copy.c_str(), " %d-%3s-%d %d:%d:%d %c%4d", &day, monthText, &year, &hour, &minute, &second, &zoneSign,
                  &zoneValue) != 8) {
    throw std::runtime_error("Invalid IMAP date: " + copy);
  }
  unsigned month = 0;
  for (unsigned index = 0; index < monthNames.size(); ++index) {
    if (toLowerCase(monthNames[index]) == toLowerCase(monthText)) {
      month = index + 1;
    }
  }
  const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{month},
                                         std::chrono::day{static_cast<unsigned>(day)}};
  if (month == 0 || !date.ok()) {
    throw std::runtime_error("Invalid IMAP date: " + copy);
  }
  const auto zoneOffset = std::chrono::hours(zoneValue / 100) + std::chrono::minutes(zoneValue % 100);
  const auto localTime = std::chrono::sys_days{date} + std::chrono::hours{hour} + std::chrono::minutes{minute} +
                         std::chrono::seconds{second};
  return zoneSign == '-' ? localTime + zoneOffset : localTime - zoneOffset;
}

std::string formatInternalDate(std::chrono::sys_seconds time) {
  const auto dayPoint = std::chrono::floor<std::chrono::days>(time);
  const std::chrono::year_month_day date{dayPoint};
  const std::chrono::hh_mm_ss timeOfDay{time - dayPoint};
  char buffer[40];
  std::snprintf(buffer, sizeof(buffer), "%02u-%s-%04d %02d:%02d:%02d +0000", static_cast<unsigned>(date.day()),
                monthNames[static_cast<unsigned>(date.month()) - 1], static_cast<int>(date.year()),
                static_cast<int>(timeOfDay.hours().count()), static_cast<int>(timeOfDay.minutes().count()),
                static_cast<int>(timeOfDay.seconds().count()));
  return buffer;
}

std::string ImapMessageReference::encode() const {
  return std::to_string(uniqueIdentifierValidity) + ":" + std::to_string(uniqueIdentifier) + ":" + mailbox;
}

ImapMessageReference ImapMessageReference::decode(const std::string& encoded) {
  const auto firstSeparator = encoded.find(':');
  const auto secondSeparator = firstSeparator == std::string::npos ? std::string::npos
                                                                   : encoded.find(':', firstSeparator + 1);
  if (secondSeparator == std::string::npos) {
    throw std::runtime_error("Invalid IMAP message identifier: " + encoded);
  }
  ImapMessageReference reference;
  reference.uniqueIdentifierValidity = static_cast<std::uint32_t>(std::stoul(encoded.substr(0, firstSeparator)));
  reference.uniqueIdentifier = static_cast<std::uint32_t>(
    std::stoul(encoded.substr(firstSeparator + 1, secondSeparator - firstSeparator - 1)));
  reference.mailbox = encoded.substr(secondSeparator + 1);
  return reference;
}

}  // namespace email_cleaner
