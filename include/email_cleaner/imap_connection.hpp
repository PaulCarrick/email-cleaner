#pragma once

#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "email_cleaner/line_transport.hpp"

namespace email_cleaner {

// Thrown when the server answers a command with NO or BAD.
class ImapCommandError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct ImapResult {
  // Each untagged response ("* ..."), with any literals included as "{size}\r\n<bytes>".
  std::vector<std::string> untaggedResponses;
  // OK, NO or BAD.
  std::string status;
  // The rest of the tagged completion line, which may hold response codes such as APPENDUID.
  std::string text;
};

// One IMAP4rev1 session: sends tagged commands and collects their responses.
class ImapConnection {
public:
  explicit ImapConnection(std::unique_ptr<LineTransport> transport);

  void open(const std::string& host, int port);
  void close();
  bool isOpen() const;

  // Sends a command and returns its result; throws ImapCommandError unless the status is OK.
  ImapResult execute(const std::string& command);

  // Sends a command ending in a literal (such as APPEND), waiting for the server's go-ahead.
  ImapResult executeWithLiteral(const std::string& commandPrefix, const std::string& literal);

  void authenticateWithOauth(const std::string& userName, const std::string& accessToken);
  void login(const std::string& userName, const std::string& password);

  bool hasCapability(const std::string& capability) const;

private:
  std::string nextTag();
  std::string readResponseUnit();
  ImapResult collectResult(const std::string& tag, const std::string* pendingLiteral);
  void refreshCapabilities();

  std::unique_ptr<LineTransport> transport;
  std::set<std::string> capabilities;
  int tagCounter = 0;
};

}  // namespace email_cleaner
