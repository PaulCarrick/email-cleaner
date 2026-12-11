#include "email_cleaner/google_authenticator.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <spawn.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <iostream>
#include <stdexcept>

#include <nlohmann/json.hpp>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include "email_cleaner/built_in_credentials.hpp"
#include "email_cleaner/keychain.hpp"
#include "email_cleaner/text_utilities.hpp"

extern char** environ;

namespace email_cleaner {

namespace {

constexpr const char* authorizationUrl = "https://accounts.google.com/o/oauth2/v2/auth";
constexpr const char* tokenUrl = "https://oauth2.googleapis.com/token";
constexpr int signInTimeoutSeconds = 300;

std::string toBase64Url(const std::string& data) {
  std::string encoded = encodeBase64(data);
  for (char& character : encoded) {
    if (character == '+') character = '-';
    if (character == '/') character = '_';
  }
  while (!encoded.empty() && encoded.back() == '=') {
    encoded.pop_back();
  }
  return encoded;
}

std::string randomBase64Url(std::size_t byteCount) {
  std::string bytes(byteCount, '\0');
  if (RAND_bytes(reinterpret_cast<unsigned char*>(bytes.data()), static_cast<int>(byteCount)) != 1) {
    throw std::runtime_error("Cannot create random data for sign-in");
  }
  return toBase64Url(bytes);
}

std::string sha256(const std::string& text) {
  unsigned char digest[SHA256_DIGEST_LENGTH];
  SHA256(reinterpret_cast<const unsigned char*>(text.data()), text.size(), digest);
  return std::string(reinterpret_cast<char*>(digest), sizeof(digest));
}

std::string decodePercentEncoding(const std::string& text) {
  std::string decoded;
  for (std::size_t index = 0; index < text.size(); ++index) {
    if (text[index] == '+') {
      decoded.push_back(' ');
    } else if (text[index] == '%' && index + 2 < text.size()) {
      decoded.push_back(static_cast<char>(std::stoi(text.substr(index + 1, 2), nullptr, 16)));
      index += 2;
    } else {
      decoded.push_back(text[index]);
    }
  }
  return decoded;
}

// Opens a URL in the default browser without going through a shell.
void openInBrowser(const std::string& url) {
#ifdef __APPLE__
  const char* program = "open";
#else
  const char* program = "xdg-open";
#endif
  std::string programName = program;
  std::string argument = url;
  char* arguments[] = {programName.data(), argument.data(), nullptr};
  pid_t processIdentifier = 0;
  posix_spawnp(&processIdentifier, program, nullptr, nullptr, arguments, environ);
}

const char* successPage =
  "<!doctype html><html><head><meta charset=\"utf-8\"><title>Email Cleaner</title></head>"
  "<body style=\"font-family:system-ui;display:grid;place-items:center;height:100vh;margin:0;color:#08060d\">"
  "<div style=\"text-align:center\"><h1 style=\"color:#aa3bff\">Signed in</h1>"
  "<p>Email Cleaner can now read this Gmail account. You can close this tab.</p></div></body></html>";

}  // namespace

std::map<std::string, std::string> parseQueryString(const std::string& query) {
  std::map<std::string, std::string> parameters;
  std::size_t position = 0;
  while (position <= query.size()) {
    const auto end = query.find('&', position);
    const std::string pair = query.substr(position, end == std::string::npos ? std::string::npos : end - position);
    const auto equals = pair.find('=');
    if (!pair.empty()) {
      parameters[decodePercentEncoding(pair.substr(0, equals))] =
        equals == std::string::npos ? std::string() : decodePercentEncoding(pair.substr(equals + 1));
    }
    if (end == std::string::npos) {
      break;
    }
    position = end + 1;
  }
  return parameters;
}

LoopbackReceiver::LoopbackReceiver() {
  socketDescriptor = ::socket(AF_INET, SOCK_STREAM, 0);
  if (socketDescriptor < 0) {
    throw std::runtime_error("Cannot open a local port for sign-in");
  }
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = 0;
  if (::bind(socketDescriptor, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0 ||
      ::listen(socketDescriptor, 4) != 0) {
    ::close(socketDescriptor);
    throw std::runtime_error("Cannot listen on a local port for sign-in");
  }
  socklen_t length = sizeof(address);
  ::getsockname(socketDescriptor, reinterpret_cast<sockaddr*>(&address), &length);
  listeningPort = ntohs(address.sin_port);
}

LoopbackReceiver::~LoopbackReceiver() {
  if (socketDescriptor >= 0) {
    ::close(socketDescriptor);
  }
}

std::map<std::string, std::string> LoopbackReceiver::waitForRedirect(int timeoutSeconds) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeoutSeconds);
  while (true) {
    const auto remaining =
      std::chrono::duration_cast<std::chrono::seconds>(deadline - std::chrono::steady_clock::now()).count();
    if (remaining <= 0) {
      throw std::runtime_error("Sign-in timed out; nothing came back from the browser");
    }
    fd_set readable;
    FD_ZERO(&readable);
    FD_SET(socketDescriptor, &readable);
    timeval timeout{static_cast<long>(remaining), 0};
    if (::select(socketDescriptor + 1, &readable, nullptr, nullptr, &timeout) <= 0) {
      continue;
    }
    const int client = ::accept(socketDescriptor, nullptr, nullptr);
    if (client < 0) {
      continue;
    }
    timeval readTimeout{10, 0};
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &readTimeout, sizeof(readTimeout));
    std::string request;
    char buffer[4096];
    while (request.find("\r\n") == std::string::npos && request.size() < 65536) {
      const auto received = ::recv(client, buffer, sizeof(buffer), 0);
      if (received <= 0) {
        break;
      }
      request.append(buffer, static_cast<std::size_t>(received));
    }
    // Request line: "GET /?code=...&state=... HTTP/1.1"
    const auto firstSpace = request.find(' ');
    const auto secondSpace = firstSpace == std::string::npos ? std::string::npos : request.find(' ', firstSpace + 1);
    const std::string target =
      secondSpace == std::string::npos ? std::string() : request.substr(firstSpace + 1, secondSpace - firstSpace - 1);
    const auto questionMark = target.find('?');
    const auto parameters =
      questionMark == std::string::npos ? std::map<std::string, std::string>() : parseQueryString(target.substr(questionMark + 1));
    const bool isRedirect = parameters.count("code") != 0 || parameters.count("error") != 0;

    const std::string body = isRedirect ? successPage : "Not found";
    const std::string response = std::string(isRedirect ? "HTTP/1.1 200 OK" : "HTTP/1.1 404 Not Found") +
                                 "\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " +
                                 std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
    ::send(client, response.data(), response.size(), 0);
    ::close(client);
    if (isRedirect) {
      return parameters;
    }
  }
}

GoogleAuthenticator::GoogleAuthenticator(const HttpClient& httpClient, const GoogleSettings& googleSettings,
                                         const AccountSettings& account)
  : httpClient(httpClient), googleSettings(googleSettings), account(account) {}

bool isGoogleSignInAvailable(const GoogleSettings& googleSettings) {
  return !googleSettings.applicationClientIdentifier.empty() || *builtInGoogleClientIdentifier != '\0';
}

std::string GoogleAuthenticator::clientIdentifier() const {
  if (!googleSettings.applicationClientIdentifier.empty()) {
    return googleSettings.applicationClientIdentifier;
  }
  if (*builtInGoogleClientIdentifier == '\0') {
    throw std::runtime_error("This copy of Email Cleaner was built without Google sign-in. Use an app password for " +
                             account.emailAddress + ".");
  }
  return builtInGoogleClientIdentifier;
}

std::string GoogleAuthenticator::clientSecret() const {
  // A client named in the settings keeps its secret in the Keychain; otherwise the built-in one is used.
  if (!googleSettings.applicationClientIdentifier.empty()) {
    const std::string secret =
      readPasswordFromKeychainIfPresent(googleClientSecretKeychainService, googleClientSecretKeychainAccount);
    if (secret.empty()) {
      throw std::runtime_error("The secret for the Google client in the settings is not in the Keychain.");
    }
    return secret;
  }
  return builtInGoogleClientSecret;
}

std::string GoogleAuthenticator::accessToken(bool forceRefresh) {
  if (!forceRefresh && !cachedAccessToken.empty()) {
    return cachedAccessToken;
  }
  const std::string refreshToken = readPasswordFromKeychainIfPresent(keychainService, account.emailAddress);
  if (!refreshToken.empty()) {
    try {
      cachedAccessToken = refreshAccessToken(refreshToken);
      return cachedAccessToken;
    } catch (const std::exception& error) {
      std::cerr << "Saved Google sign-in for \"" << account.name << "\" could not be used (" << error.what()
                << "); signing in again.\n";
    }
  }
  cachedAccessToken = signInWithBrowser();
  return cachedAccessToken;
}

std::string GoogleAuthenticator::refreshAccessToken(const std::string& refreshToken) {
  const auto response = httpClient.postForm(tokenUrl, {
    {"client_id", clientIdentifier()},
    {"client_secret", clientSecret()},
    {"grant_type", "refresh_token"},
    {"refresh_token", refreshToken},
  });
  if (response.statusCode != 200) {
    throw std::runtime_error("refresh failed with HTTP " + std::to_string(response.statusCode));
  }
  return storeTokensFromResponse(response.body);
}

std::string GoogleAuthenticator::signInWithBrowser() {
  const std::string secret = clientSecret();
  LoopbackReceiver receiver;
  const std::string redirectUrl = "http://127.0.0.1:" + std::to_string(receiver.port());
  const std::string codeVerifier = randomBase64Url(48);
  const std::string state = randomBase64Url(16);

  const std::string url = std::string(authorizationUrl) +
                          "?client_id=" + HttpClient::urlEncode(clientIdentifier()) +
                          "&redirect_uri=" + HttpClient::urlEncode(redirectUrl) + "&response_type=code" +
                          "&scope=" + HttpClient::urlEncode(scopes) +
                          "&code_challenge=" + toBase64Url(sha256(codeVerifier)) + "&code_challenge_method=S256" +
                          "&state=" + state + "&access_type=offline&prompt=consent" +
                          "&login_hint=" + HttpClient::urlEncode(account.emailAddress);

  std::cout << "\nSign in to account \"" << account.name << "\" (" << account.emailAddress
            << "):\n  To sign in with Google, open this page in your browser: " << url << "\n"
            << std::flush;
  openInBrowser(url);

  const auto parameters = receiver.waitForRedirect(signInTimeoutSeconds);
  if (parameters.count("error") != 0) {
    throw std::runtime_error("Google sign-in for \"" + account.name + "\" was not completed: " + parameters.at("error"));
  }
  if (parameters.count("state") == 0 || parameters.at("state") != state) {
    throw std::runtime_error("Google sign-in answer did not match the request; please try again");
  }

  const auto response = httpClient.postForm(tokenUrl, {
    {"client_id", clientIdentifier()},
    {"client_secret", secret},
    {"code", parameters.at("code")},
    {"code_verifier", codeVerifier},
    {"grant_type", "authorization_code"},
    {"redirect_uri", redirectUrl},
  });
  if (response.statusCode != 200) {
    throw std::runtime_error("Google sign-in failed (HTTP " + std::to_string(response.statusCode) +
                             "): " + response.body.substr(0, 400));
  }
  return storeTokensFromResponse(response.body);
}

std::string GoogleAuthenticator::storeTokensFromResponse(const std::string& responseBody) {
  const auto tokenDocument = nlohmann::json::parse(responseBody);
  const auto accessTokenText = tokenDocument.at("access_token").get<std::string>();
  const auto refreshToken = tokenDocument.value("refresh_token", std::string());
  if (!refreshToken.empty()) {
    writePasswordToKeychain(keychainService, account.emailAddress, refreshToken);
  }
  return accessTokenText;
}

}  // namespace email_cleaner
