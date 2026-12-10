#include "email_cleaner/imap_connection.hpp"

#include <cstdio>
#include <regex>
#include <utility>

#include "email_cleaner/imap_protocol.hpp"
#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

namespace {

// Returns the size of a literal announced at the end of a line ("{123}" or "{123+}"), if any.
std::optional<std::size_t> trailingLiteralSize(const std::string& line) {
  static const std::regex literalPattern(R"(\{(\d+)\+?\}$)");
  std::smatch match;
  if (std::regex_search(line, match, literalPattern)) {
    return static_cast<std::size_t>(std::stoull(match[1].str()));
  }
  return std::nullopt;
}

}  // namespace

ImapConnection::ImapConnection(std::unique_ptr<LineTransport> transport) : transport(std::move(transport)) {}

void ImapConnection::open(const std::string& host, int port) {
  transport->open(host, port);
  const std::string greeting = readResponseUnit();
  if (greeting.rfind("* OK", 0) != 0 && greeting.rfind("* PREAUTH", 0) != 0) {
    transport->close();
    throw ConnectionLostError("Unexpected IMAP greeting from " + host + ": " + greeting);
  }
  refreshCapabilities();
}

void ImapConnection::close() {
  if (transport->isOpen()) {
    try {
      execute("LOGOUT");
    } catch (const std::exception&) {
      // The server may close first; nothing else to do.
    }
    transport->close();
  }
}

bool ImapConnection::isOpen() const {
  return transport->isOpen();
}

std::string ImapConnection::nextTag() {
  char tag[16];
  std::snprintf(tag, sizeof(tag), "A%04d", ++tagCounter);
  return tag;
}

std::string ImapConnection::readResponseUnit() {
  std::string line = transport->readLine();
  std::string unit = line;
  while (const auto literalSize = trailingLiteralSize(line)) {
    unit += "\r\n";
    unit += transport->readExactly(*literalSize);
    line = transport->readLine();
    unit += line;
  }
  return unit;
}

ImapResult ImapConnection::collectResult(const std::string& tag, const std::string* pendingLiteral) {
  ImapResult result;
  while (true) {
    const std::string unit = readResponseUnit();
    if (unit.rfind("+", 0) == 0) {
      if (pendingLiteral != nullptr) {
        transport->write(*pendingLiteral);
        transport->write("\r\n");
        pendingLiteral = nullptr;
      } else {
        // An unexpected continuation (for example an authentication error challenge): answer empty.
        transport->write("\r\n");
      }
      continue;
    }
    if (unit.rfind(tag + " ", 0) == 0) {
      const std::string completion = unit.substr(tag.size() + 1);
      const auto separator = completion.find(' ');
      result.status = completion.substr(0, separator);
      result.text = separator == std::string::npos ? std::string() : completion.substr(separator + 1);
      return result;
    }
    if (unit.rfind("* BYE", 0) == 0) {
      // The server is ending the session; the tagged reply will not come.
      transport->close();
      throw ConnectionLostError("Server closed the session: " + unit);
    }
    result.untaggedResponses.push_back(unit);
  }
}

ImapResult ImapConnection::execute(const std::string& command) {
  const std::string tag = nextTag();
  transport->write(tag + " " + command + "\r\n");
  ImapResult result = collectResult(tag, nullptr);
  if (toLowerCase(result.status) != "ok") {
    // Keep tokens out of error messages.
    std::string shownCommand = command;
    for (const char* secretCommand : {"AUTHENTICATE", "LOGIN"}) {
      if (command.rfind(secretCommand, 0) == 0) {
        shownCommand = secretCommand;
      }
    }
    throw ImapCommandError("IMAP command \"" + shownCommand + "\" failed: " + result.status + " " + result.text);
  }
  return result;
}

ImapResult ImapConnection::executeWithLiteral(const std::string& commandPrefix, const std::string& literal) {
  const std::string tag = nextTag();
  transport->write(tag + " " + commandPrefix + " {" + std::to_string(literal.size()) + "}\r\n");
  ImapResult result = collectResult(tag, &literal);
  if (toLowerCase(result.status) != "ok") {
    throw ImapCommandError("IMAP command \"" + commandPrefix + "\" failed: " + result.status + " " + result.text);
  }
  return result;
}

void ImapConnection::authenticateWithOauth(const std::string& userName, const std::string& accessToken) {
  const std::string initialResponse = "user=" + userName + "\x01" + "auth=Bearer " + accessToken + "\x01\x01";
  execute("AUTHENTICATE XOAUTH2 " + encodeBase64(initialResponse));
  refreshCapabilities();
}

void ImapConnection::login(const std::string& userName, const std::string& password) {
  if (hasCapability("LOGINDISABLED")) {
    throw ImapCommandError("The server does not allow password sign-in");
  }
  execute("LOGIN " + quoteImapString(userName) + " " + quoteImapString(password));
  refreshCapabilities();
}

void ImapConnection::refreshCapabilities() {
  const auto result = execute("CAPABILITY");
  capabilities.clear();
  for (const auto& response : result.untaggedResponses) {
    if (toUpperCase(response).rfind("* CAPABILITY", 0) != 0) {
      continue;
    }
    const auto values = parseImapValues(response);
    if (values.size() >= 2 && values[1].isAtom("CAPABILITY")) {
      for (std::size_t index = 2; index < values.size(); ++index) {
        capabilities.insert(toUpperCase(values[index].text));
      }
    }
  }
}

bool ImapConnection::hasCapability(const std::string& capability) const {
  return capabilities.count(toUpperCase(capability)) != 0;
}

}  // namespace email_cleaner
