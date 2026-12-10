#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>

namespace email_cleaner {

// Thrown when the connection drops or cannot be opened; callers may reconnect and retry.
class ConnectionLostError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

// A byte stream read line by line, used by the IMAP client. Tests replace it with a script.
class LineTransport {
public:
  virtual ~LineTransport() = default;

  virtual void open(const std::string& host, int port) = 0;
  virtual void close() = 0;
  virtual bool isOpen() const = 0;
  virtual void write(std::string_view data) = 0;
  // Returns the next line without its trailing CRLF.
  virtual std::string readLine() = 0;
  virtual std::string readExactly(std::size_t count) = 0;
};

}  // namespace email_cleaner
