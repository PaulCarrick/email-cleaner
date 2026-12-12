#include "email_cleaner/tls_transport.hpp"

#include "email_cleaner/socket_support.hpp"

#ifdef _WIN32
// Before the OpenSSL headers, which undo the names wincrypt.h defines that clash with theirs.
#include <wincrypt.h>
#endif

#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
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

#ifdef _WIN32
// OpenSSL does not read the Windows certificate store, so copy its trusted roots into the context.
void loadWindowsTrustedCertificates(SSL_CTX* context) {
  X509_STORE* store = SSL_CTX_get_cert_store(context);
  for (const wchar_t* storeName : {L"ROOT", L"CA"}) {
    HCERTSTORE systemStore = CertOpenSystemStoreW(0, storeName);
    if (systemStore == nullptr) {
      continue;
    }
    PCCERT_CONTEXT certificate = nullptr;
    while ((certificate = CertEnumCertificatesInStore(systemStore, certificate)) != nullptr) {
      const unsigned char* encoded = certificate->pbCertEncoded;
      X509* parsed = d2i_X509(nullptr, &encoded, static_cast<long>(certificate->cbCertEncoded));
      if (parsed != nullptr) {
        X509_STORE_add_cert(store, parsed);  // Duplicates are ignored.
        X509_free(parsed);
      }
    }
    CertCloseStore(systemStore, 0);
  }
  ERR_clear_error();
}
#endif

std::string describeLookupError(int lookupResult) {
#ifdef _WIN32
  return gai_strerrorA(lookupResult);  // gai_strerror is the wide-character form when UNICODE is set.
#else
  return gai_strerror(lookupResult);
#endif
}

}  // namespace

TlsTransport::TlsTransport() {
  context = SSL_CTX_new(TLS_client_method());
  if (context == nullptr) {
    throw std::runtime_error("Cannot create TLS context: " + describeOpenSslError());
  }
  SSL_CTX_set_min_proto_version(context, TLS1_2_VERSION);
  SSL_CTX_set_verify(context, SSL_VERIFY_PEER, nullptr);
#ifdef _WIN32
  loadWindowsTrustedCertificates(context);
#else
  if (SSL_CTX_set_default_verify_paths(context) != 1) {
    throw std::runtime_error("Cannot load trusted certificates: " + describeOpenSslError());
  }
#endif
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
  initializeSockets();
  addrinfo* addresses = nullptr;
  const int lookupResult = getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &addresses);
  if (lookupResult != 0) {
    throw ConnectionLostError("Cannot resolve " + host + ": " + describeLookupError(lookupResult));
  }
  for (addrinfo* address = addresses; address != nullptr; address = address->ai_next) {
    socketDescriptor = openSocket(address->ai_family, address->ai_socktype, address->ai_protocol);
    if (socketDescriptor == invalidSocket) {
      continue;
    }
    if (::connect(socketDescriptor, address->ai_addr, static_cast<int>(address->ai_addrlen)) == 0) {
      break;
    }
    closeSocket(socketDescriptor);
    socketDescriptor = invalidSocket;
  }
  freeaddrinfo(addresses);
  if (socketDescriptor == invalidSocket) {
    throw ConnectionLostError("Cannot connect to " + host + ":" + std::to_string(port));
  }

  setSocketTimeouts(socketDescriptor, socketTimeoutSeconds);

  connection = SSL_new(context);
  // OpenSSL takes a Winsock SOCKET as an int; its value always fits.
  SSL_set_fd(connection, static_cast<int>(socketDescriptor));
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
  closeSocket(socketDescriptor);
  socketDescriptor = invalidSocket;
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
