#include "email_cleaner/mime_parser.hpp"

#include <iconv.h>

#include <cctype>
#include <optional>
#include <vector>

#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

namespace {

constexpr int maximumMultipartDepth = 8;

std::string trim(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) {
    return {};
  }
  const auto last = text.find_last_not_of(" \t\r\n");
  return std::string(text.substr(first, last - first + 1));
}

int hexadecimalValue(char character) {
  if (character >= '0' && character <= '9') return character - '0';
  if (character >= 'A' && character <= 'F') return character - 'A' + 10;
  if (character >= 'a' && character <= 'f') return character - 'a' + 10;
  return -1;
}

void appendUtf8(std::string& output, unsigned codePoint) {
  if (codePoint < 0x80) {
    output.push_back(static_cast<char>(codePoint));
  } else if (codePoint < 0x800) {
    output.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
    output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
  } else if (codePoint < 0x10000) {
    output.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
    output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
    output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
  } else if (codePoint < 0x110000) {
    output.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
    output.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
    output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
    output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
  }
}

// Main value of a structured header (before the first ";") and its parameters.
struct HeaderValue {
  std::string value;
  std::map<std::string, std::string> parameters;
};

HeaderValue parseStructuredHeader(std::string_view text) {
  HeaderValue result;
  std::size_t position = text.find(';');
  result.value = toLowerCase(trim(text.substr(0, position)));
  while (position != std::string_view::npos && position < text.size()) {
    ++position;
    const auto equals = text.find('=', position);
    if (equals == std::string_view::npos) {
      break;
    }
    const std::string name = toLowerCase(trim(text.substr(position, equals - position)));
    std::size_t valueStart = equals + 1;
    while (valueStart < text.size() && (text[valueStart] == ' ' || text[valueStart] == '\t')) {
      ++valueStart;
    }
    std::string value;
    if (valueStart < text.size() && text[valueStart] == '"') {
      std::size_t valueEnd = valueStart + 1;
      while (valueEnd < text.size() && text[valueEnd] != '"') {
        if (text[valueEnd] == '\\' && valueEnd + 1 < text.size()) {
          ++valueEnd;
        }
        value.push_back(text[valueEnd]);
        ++valueEnd;
      }
      position = text.find(';', valueEnd);
    } else {
      position = text.find(';', valueStart);
      value = trim(text.substr(valueStart, position == std::string_view::npos ? std::string_view::npos
                                                                              : position - valueStart));
    }
    result.parameters[name] = value;
  }
  return result;
}

std::string decodeTransferEncoding(std::string_view body, const std::string& transferEncoding) {
  const std::string encoding = toLowerCase(trim(transferEncoding));
  if (encoding == "base64") {
    return decodeBase64(body);
  }
  if (encoding == "quoted-printable") {
    return decodeQuotedPrintable(body, false);
  }
  return std::string(body);
}

struct ExtractedText {
  std::optional<std::string> plainText;
  std::optional<std::string> htmlText;
  bool sawAttachment = false;
};

void extractText(const std::map<std::string, std::string>& headers, std::string_view body, int depth,
                 ExtractedText& extracted) {
  const auto contentTypeIterator = headers.find("content-type");
  const HeaderValue contentType =
    parseStructuredHeader(contentTypeIterator == headers.end() ? "text/plain" : contentTypeIterator->second);
  const auto dispositionIterator = headers.find("content-disposition");
  if (dispositionIterator != headers.end() &&
      parseStructuredHeader(dispositionIterator->second).value == "attachment") {
    extracted.sawAttachment = true;
    return;
  }
  const auto encodingIterator = headers.find("content-transfer-encoding");
  const std::string transferEncoding = encodingIterator == headers.end() ? "" : encodingIterator->second;

  if (contentType.value.rfind("multipart/", 0) == 0) {
    const auto boundaryIterator = contentType.parameters.find("boundary");
    if (boundaryIterator == contentType.parameters.end() || depth >= maximumMultipartDepth) {
      return;
    }
    const std::string delimiter = "--" + boundaryIterator->second;
    std::size_t position = body.find(delimiter);
    while (position != std::string_view::npos) {
      std::size_t partStart = position + delimiter.size();
      if (body.substr(partStart, 2) == "--") {
        break;
      }
      const auto lineEnd = body.find('\n', partStart);
      if (lineEnd == std::string_view::npos) {
        break;
      }
      partStart = lineEnd + 1;
      const auto nextDelimiter = body.find(delimiter, partStart);
      const std::string_view part = body.substr(partStart, nextDelimiter == std::string_view::npos
                                                             ? std::string_view::npos
                                                             : nextDelimiter - partStart);
      const auto [partHeaders, partBody] = splitHeaderAndBody(part);
      extractText(parseHeaders(partHeaders), partBody, depth + 1, extracted);
      position = nextDelimiter;
    }
    return;
  }

  const auto charsetIterator = contentType.parameters.find("charset");
  const std::string charset = charsetIterator == contentType.parameters.end() ? "utf-8" : charsetIterator->second;
  if (contentType.value == "text/plain" && !extracted.plainText) {
    extracted.plainText = convertToUtf8(decodeTransferEncoding(body, transferEncoding), charset);
  } else if (contentType.value == "text/html" && !extracted.htmlText) {
    extracted.htmlText = htmlToText(convertToUtf8(decodeTransferEncoding(body, transferEncoding), charset));
  }
}

std::string extractDisplayName(const std::string& fromHeader) {
  const auto open = fromHeader.rfind('<');
  if (open == std::string::npos || open == 0) {
    return {};
  }
  std::string name = trim(fromHeader.substr(0, open));
  if (name.size() >= 2 && name.front() == '"' && name.back() == '"') {
    name = name.substr(1, name.size() - 2);
  }
  return name;
}

std::string extractAddress(const std::string& fromHeader) {
  const auto open = fromHeader.rfind('<');
  const auto close = fromHeader.rfind('>');
  if (open != std::string::npos && close != std::string::npos && close > open) {
    return toLowerCase(trim(fromHeader.substr(open + 1, close - open - 1)));
  }
  return toLowerCase(trim(fromHeader));
}

}  // namespace

std::pair<std::string_view, std::string_view> splitHeaderAndBody(std::string_view rawMessage) {
  const auto crlfBreak = rawMessage.find("\r\n\r\n");
  const auto lfBreak = rawMessage.find("\n\n");
  if (crlfBreak != std::string_view::npos && (lfBreak == std::string_view::npos || crlfBreak <= lfBreak)) {
    return {rawMessage.substr(0, crlfBreak), rawMessage.substr(crlfBreak + 4)};
  }
  if (lfBreak != std::string_view::npos) {
    return {rawMessage.substr(0, lfBreak), rawMessage.substr(lfBreak + 2)};
  }
  return {rawMessage, std::string_view()};
}

std::map<std::string, std::string> parseHeaders(std::string_view headerSection) {
  std::map<std::string, std::string> headers;
  std::string currentName;
  std::string currentValue;
  const auto storeCurrent = [&] {
    if (!currentName.empty() && headers.count(currentName) == 0) {
      headers[currentName] = trim(currentValue);
    }
  };
  std::size_t position = 0;
  while (position <= headerSection.size()) {
    auto lineEnd = headerSection.find('\n', position);
    std::string_view line = headerSection.substr(position, lineEnd == std::string_view::npos ? std::string_view::npos
                                                                                             : lineEnd - position);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    if (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
      currentValue += " " + trim(line);
    } else if (!line.empty()) {
      storeCurrent();
      const auto colon = line.find(':');
      if (colon == std::string_view::npos) {
        currentName.clear();
      } else {
        currentName = toLowerCase(trim(line.substr(0, colon)));
        currentValue = std::string(line.substr(colon + 1));
      }
    }
    if (lineEnd == std::string_view::npos) {
      break;
    }
    position = lineEnd + 1;
  }
  storeCurrent();
  return headers;
}

std::string decodeQuotedPrintable(std::string_view text, bool underscoreIsSpace) {
  std::string decoded;
  decoded.reserve(text.size());
  for (std::size_t index = 0; index < text.size(); ++index) {
    const char character = text[index];
    if (character == '=' && index + 1 < text.size()) {
      if (text[index + 1] == '\r' || text[index + 1] == '\n') {
        // Soft line break.
        index += (text[index + 1] == '\r' && index + 2 < text.size() && text[index + 2] == '\n') ? 2 : 1;
        continue;
      }
      if (index + 2 < text.size()) {
        const int high = hexadecimalValue(text[index + 1]);
        const int low = hexadecimalValue(text[index + 2]);
        if (high >= 0 && low >= 0) {
          decoded.push_back(static_cast<char>(high * 16 + low));
          index += 2;
          continue;
        }
      }
    }
    decoded.push_back(underscoreIsSpace && character == '_' ? ' ' : character);
  }
  return decoded;
}

std::string decodeEncodedWords(std::string_view text) {
  std::string decoded;
  std::size_t position = 0;
  bool previousWasEncoded = false;
  while (position < text.size()) {
    const auto start = text.find("=?", position);
    if (start == std::string_view::npos) {
      decoded.append(text.substr(position));
      break;
    }
    const auto charsetEnd = text.find('?', start + 2);
    const auto encodingEnd = charsetEnd == std::string_view::npos ? charsetEnd : text.find('?', charsetEnd + 1);
    const auto end = encodingEnd == std::string_view::npos ? encodingEnd : text.find("?=", encodingEnd + 1);
    if (end == std::string_view::npos) {
      decoded.append(text.substr(position));
      break;
    }
    const std::string_view between = text.substr(position, start - position);
    // Whitespace between two encoded words is not part of the text.
    if (!(previousWasEncoded && trim(between).empty())) {
      decoded.append(between);
    }
    std::string charset(text.substr(start + 2, charsetEnd - start - 2));
    const auto languageSeparator = charset.find('*');
    if (languageSeparator != std::string::npos) {
      charset.erase(languageSeparator);
    }
    const char encoding = static_cast<char>(std::toupper(static_cast<unsigned char>(text[charsetEnd + 1])));
    const std::string_view payload = text.substr(encodingEnd + 1, end - encodingEnd - 1);
    const std::string bytes = encoding == 'B' ? decodeBase64(payload) : decodeQuotedPrintable(payload, true);
    decoded += convertToUtf8(bytes, charset);
    previousWasEncoded = true;
    position = end + 2;
  }
  return decoded;
}

std::string convertToUtf8(std::string_view text, std::string_view charset) {
  const std::string normalizedCharset = toLowerCase(trim(charset));
  if (normalizedCharset.empty() || normalizedCharset == "utf-8" || normalizedCharset == "utf8" ||
      normalizedCharset == "us-ascii" || normalizedCharset == "ascii") {
    return std::string(text);
  }
  iconv_t converter = iconv_open("UTF-8", normalizedCharset.c_str());
  if (converter == reinterpret_cast<iconv_t>(-1)) {
    return std::string(text);
  }
  std::string input(text);
  std::string output(input.size() * 4 + 16, '\0');
  char* inputPointer = input.data();
  std::size_t inputRemaining = input.size();
  char* outputPointer = output.data();
  std::size_t outputRemaining = output.size();
  const std::size_t result = iconv(converter, &inputPointer, &inputRemaining, &outputPointer, &outputRemaining);
  iconv_close(converter);
  if (result == static_cast<std::size_t>(-1)) {
    return std::string(text);
  }
  output.resize(output.size() - outputRemaining);
  return output;
}

std::string htmlToText(std::string_view html) {
  std::string text;
  text.reserve(html.size() / 2);
  const std::string lowerHtml = toLowerCase(html);
  std::size_t position = 0;
  while (position < html.size()) {
    const char character = html[position];
    if (character == '<') {
      for (const char* skippedElement : {"script", "style", "head"}) {
        const std::string openTag = std::string("<") + skippedElement;
        if (lowerHtml.compare(position, openTag.size(), openTag) == 0) {
          const auto closeTag = lowerHtml.find(std::string("</") + skippedElement, position);
          position = closeTag == std::string::npos ? html.size() : closeTag;
          break;
        }
      }
      const auto tagEnd = html.find('>', position);
      position = tagEnd == std::string_view::npos ? html.size() : tagEnd + 1;
      text.push_back(' ');
      continue;
    }
    if (character == '&') {
      const auto semicolon = html.find(';', position);
      if (semicolon != std::string_view::npos && semicolon - position <= 10) {
        const std::string entity = toLowerCase(html.substr(position + 1, semicolon - position - 1));
        std::optional<unsigned> codePoint;
        if (entity == "nbsp") codePoint = ' ';
        else if (entity == "amp") codePoint = '&';
        else if (entity == "lt") codePoint = '<';
        else if (entity == "gt") codePoint = '>';
        else if (entity == "quot") codePoint = '"';
        else if (entity == "apos") codePoint = '\'';
        else if (entity.size() > 1 && entity[0] == '#') {
          try {
            codePoint = entity[1] == 'x' ? std::stoul(entity.substr(2), nullptr, 16) : std::stoul(entity.substr(1));
          } catch (const std::exception&) {
            codePoint.reset();
          }
        }
        if (codePoint) {
          appendUtf8(text, *codePoint);
          position = semicolon + 1;
          continue;
        }
      }
    }
    text.push_back(character);
    ++position;
  }
  return text;
}

ParsedEmail parseEmail(std::string_view headerSection, std::string_view bodySection) {
  const auto headers = parseHeaders(headerSection);
  const auto headerValue = [&](const std::string& name) {
    const auto iterator = headers.find(name);
    return iterator == headers.end() ? std::string() : iterator->second;
  };

  ParsedEmail email;
  email.messageIdentifier = trim(headerValue("message-id"));
  email.subject = decodeEncodedWords(headerValue("subject"));
  const std::string from = decodeEncodedWords(headerValue("from"));
  email.senderAddress = extractAddress(from);
  email.senderName = extractDisplayName(from);
  email.recipients = decodeEncodedWords(headerValue("to"));
  const std::string carbonCopy = decodeEncodedWords(headerValue("cc"));
  if (!carbonCopy.empty()) {
    email.recipients += (email.recipients.empty() ? "" : ", ") + carbonCopy;
  }
  const auto contentTypeIterator = headers.find("content-type");
  if (contentTypeIterator != headers.end() &&
      toLowerCase(contentTypeIterator->second).find("multipart/mixed") != std::string::npos) {
    email.hasAttachments = true;
  }

  ExtractedText extracted;
  extractText(headers, bodySection, 0, extracted);
  email.hasAttachments = email.hasAttachments || extracted.sawAttachment;
  if (extracted.plainText) {
    email.bodyText = *extracted.plainText;
  } else if (extracted.htmlText) {
    email.bodyText = *extracted.htmlText;
  }
  return email;
}

}  // namespace email_cleaner
