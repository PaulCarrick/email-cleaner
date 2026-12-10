#include "email_cleaner/text_utilities.hpp"

#include <cctype>

namespace email_cleaner {

std::string toLowerCase(std::string_view text) {
  std::string result(text);
  for (char& character : result) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return result;
}

std::string toUpperCase(std::string_view text) {
  std::string result(text);
  for (char& character : result) {
    character = static_cast<char>(std::toupper(static_cast<unsigned char>(character)));
  }
  return result;
}

namespace {

constexpr char base64Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

int base64Value(char character) {
  if (character >= 'A' && character <= 'Z') return character - 'A';
  if (character >= 'a' && character <= 'z') return character - 'a' + 26;
  if (character >= '0' && character <= '9') return character - '0' + 52;
  if (character == '+' || character == '-') return 62;
  if (character == '/' || character == '_') return 63;
  return -1;
}

}  // namespace

std::string encodeBase64(std::string_view data) {
  std::string encoded;
  encoded.reserve((data.size() + 2) / 3 * 4);
  std::size_t index = 0;
  while (index + 2 < data.size()) {
    const unsigned value = (static_cast<unsigned char>(data[index]) << 16) |
                           (static_cast<unsigned char>(data[index + 1]) << 8) |
                           static_cast<unsigned char>(data[index + 2]);
    encoded.push_back(base64Alphabet[(value >> 18) & 0x3F]);
    encoded.push_back(base64Alphabet[(value >> 12) & 0x3F]);
    encoded.push_back(base64Alphabet[(value >> 6) & 0x3F]);
    encoded.push_back(base64Alphabet[value & 0x3F]);
    index += 3;
  }
  const std::size_t remaining = data.size() - index;
  if (remaining > 0) {
    unsigned value = static_cast<unsigned char>(data[index]) << 16;
    if (remaining == 2) {
      value |= static_cast<unsigned char>(data[index + 1]) << 8;
    }
    encoded.push_back(base64Alphabet[(value >> 18) & 0x3F]);
    encoded.push_back(base64Alphabet[(value >> 12) & 0x3F]);
    encoded.push_back(remaining == 2 ? base64Alphabet[(value >> 6) & 0x3F] : '=');
    encoded.push_back('=');
  }
  return encoded;
}

std::string decodeBase64(std::string_view text) {
  std::string decoded;
  unsigned accumulator = 0;
  int bitCount = 0;
  for (const char character : text) {
    if (std::isspace(static_cast<unsigned char>(character))) {
      continue;
    }
    if (character == '=') {
      break;
    }
    const int value = base64Value(character);
    if (value < 0) {
      break;
    }
    accumulator = (accumulator << 6) | static_cast<unsigned>(value);
    bitCount += 6;
    if (bitCount >= 8) {
      bitCount -= 8;
      decoded.push_back(static_cast<char>((accumulator >> bitCount) & 0xFF));
    }
  }
  return decoded;
}

std::string normalizeWhitespace(std::string_view text) {
  std::string result;
  result.reserve(text.size());
  bool pendingSpace = false;
  for (const char character : text) {
    if (std::isspace(static_cast<unsigned char>(character))) {
      pendingSpace = !result.empty();
      continue;
    }
    if (pendingSpace) {
      result.push_back(' ');
      pendingSpace = false;
    }
    result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
  }
  return result;
}

std::uint64_t computeStableHash(std::string_view text) {
  std::uint64_t hash = 14695981039346656037ULL;
  for (const char character : text) {
    hash ^= static_cast<unsigned char>(character);
    hash *= 1099511628211ULL;
  }
  return hash;
}

}  // namespace email_cleaner
