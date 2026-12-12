#pragma once

#include <string>

#include "email_cleaner/line_transport.hpp"
#include "email_cleaner/socket_support.hpp"

typedef struct ssl_ctx_st SSL_CTX;
typedef struct ssl_st SSL;

namespace email_cleaner {

// TLS connection using OpenSSL, with certificate and host name verification.
class TlsTransport : public LineTransport {
public:
  TlsTransport();
  ~TlsTransport() override;
  TlsTransport(const TlsTransport&) = delete;
  TlsTransport& operator=(const TlsTransport&) = delete;

  void open(const std::string& host, int port) override;
  void close() override;
  bool isOpen() const override;
  void write(std::string_view data) override;
  std::string readLine() override;
  std::string readExactly(std::size_t count) override;

private:
  void fillBuffer();

  SSL_CTX* context = nullptr;
  SSL* connection = nullptr;
  SocketHandle socketDescriptor = invalidSocket;
  std::string buffer;
};

}  // namespace email_cleaner
