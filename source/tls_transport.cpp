#include "email_cleaner/tls_transport.hpp"

#include <netdb.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509_vfy.h>

namespace email_cleaner {

namespace {

constexpr int socketTimeoutSeconds = 120;
constexpr std::size_t maximumLineLength = 16 * 1024 * 1024;

std::string describeOpenSslError() {
  const unsigned long errorCode = ERR_get_error();
  if (errorCode == 0) {
    return "unknown TLS error";
  }
  char text[256];
  ERR_error_string_n(errorCode, text, sizeof(text));
  return text;
}

}  // namespace

TlsTransport::TlsTransport() {
  context = SSL_CTX_new(TLS_client_method());
  if (context == nullptr) {
    throw std::runtime_error("Cannot create TLS context: " + describeOpenSslError());
  }
  SSL_CTX_set_min_proto_version(context, TLS1_2_VERSION);
  SSL_CTX_set_verify(context, SSL_VERIFY_PEER, nullptr);
  if (SSL_CTX_set_default_verify_paths(context) != 1) {
    throw std::runtime_error("Cannot load trusted certificates: " + describeOpenSslError());
  }
}

TlsTransport::~TlsTransport() {
  close();
  SSL_CTX_free(context);
}

void TlsTransport::open(const std::string& host, int port) {
  close();

  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* addresses = nullptr;
  const int lookupResult = getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &addresses);
  if (lookupResult != 0) {
    throw ConnectionLostError("Cannot resolve " + host + ": " + gai_strerror(lookupResult));
  }
  for (addrinfo* address = addresses; address != nullptr; address = address->ai_next) {
    socketDescriptor = ::socket(address->ai_family, address->ai_socktype, address->ai_protocol);
    if (socketDescriptor < 0) {
      continue;
    }
    if (::connect(socketDescriptor, address->ai_addr, address->ai_addrlen) == 0) {
      break;
    }
    ::close(socketDescriptor);
    socketDescriptor = -1;
  }
  freeaddrinfo(addresses);
  if (socketDescriptor < 0) {
    throw ConnectionLostError("Cannot connect to " + host + ":" + std::to_string(port));
  }

  timeval timeout{socketTimeoutSeconds, 0};
  setsockopt(socketDescriptor, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
  setsockopt(socketDescriptor, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

  connection = SSL_new(context);
  SSL_set_fd(connection, socketDescriptor);
  SSL_set_tlsext_host_name(connection, host.c_str());
  SSL_set1_host(connection, host.c_str());
  if (SSL_connect(connection) != 1) {
    const std::string reason = describeOpenSslError();
    close();
    throw ConnectionLostError("TLS handshake with " + host + " failed: " + reason);
  }
  if (SSL_get_verify_result(connection) != X509_V_OK) {
    close();
    throw ConnectionLostError("Certificate for " + host + " could not be verified");
  }
}

void TlsTransport::close() {
  if (connection != nullptr) {
    SSL_shutdown(connection);
    SSL_free(connection);
    connection = nullptr;
  }
  if (socketDescriptor >= 0) {
    ::close(socketDescriptor);
    socketDescriptor = -1;
  }
  buffer.clear();
}

bool TlsTransport::isOpen() const {
  return connection != nullptr;
}

void TlsTransport::write(std::string_view data) {
  if (connection == nullptr) {
    throw ConnectionLostError("Connection is closed");
  }
  while (!data.empty()) {
    const int written = SSL_write(connection, data.data(), static_cast<int>(data.size()));
    if (written <= 0) {
      close();
      throw ConnectionLostError("Write failed: " + describeOpenSslError());
    }
    data.remove_prefix(static_cast<std::size_t>(written));
  }
}

void TlsTransport::fillBuffer() {
  if (connection == nullptr) {
    throw ConnectionLostError("Connection is closed");
  }
  char chunk[16384];
  const int received = SSL_read(connection, chunk, sizeof(chunk));
  if (received <= 0) {
    close();
    throw ConnectionLostError("Connection closed by server or timed out");
  }
  buffer.append(chunk, static_cast<std::size_t>(received));
}

std::string TlsTransport::readLine() {
  std::size_t searchStart = 0;
  while (true) {
    const auto lineEnd = buffer.find("\r\n", searchStart);
    if (lineEnd != std::string::npos) {
      std::string line = buffer.substr(0, lineEnd);
      buffer.erase(0, lineEnd + 2);
      return line;
    }
    if (buffer.size() > maximumLineLength) {
      close();
      throw ConnectionLostError("Server sent an overly long line");
    }
    searchStart = buffer.empty() ? 0 : buffer.size() - 1;
    fillBuffer();
  }
}

std::string TlsTransport::readExactly(std::size_t count) {
  while (buffer.size() < count) {
    fillBuffer();
  }
  std::string data = buffer.substr(0, count);
  buffer.erase(0, count);
  return data;
}

}  // namespace email_cleaner
