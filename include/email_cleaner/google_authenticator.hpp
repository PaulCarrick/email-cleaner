#pragma once

#include <map>
#include <string>

#include "email_cleaner/access_token_source.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/settings.hpp"
#include "email_cleaner/socket_support.hpp"

namespace email_cleaner {

// Signs in to one Google account with Google's browser sign-in (OAuth 2.0 for desktop apps:
// a loopback redirect with PKCE) and keeps the refresh token in the secrets file. Gmail then
// accepts the access token over IMAP, so no app password or 2-Step Verification is needed.
class GoogleAuthenticator : public AccessTokenSource {
public:
  GoogleAuthenticator(const HttpClient& httpClient, const GoogleSettings& googleSettings, const AccountSettings& account);

  std::string accessToken(bool forceRefresh) override;

  static constexpr const char* keychainService = "email-cleaner-google-sign-in";
  static constexpr const char* scopes = "https://mail.google.com/";

private:
  std::string refreshAccessToken(const std::string& refreshToken);
  std::string signInWithBrowser();
  std::string storeTokensFromResponse(const std::string& responseBody);
  std::string clientIdentifier() const;
  std::string clientSecret() const;

  const HttpClient& httpClient;
  const GoogleSettings& googleSettings;
  const AccountSettings& account;
  std::string cachedAccessToken;
};

// True when "Sign in with Google" can be used: the build has a client, or the settings name one.
bool isGoogleSignInAvailable(const GoogleSettings& googleSettings);

// Waits for the browser's redirect on a loopback port; exposed for tests.
class LoopbackReceiver {
public:
  LoopbackReceiver();
  ~LoopbackReceiver();
  LoopbackReceiver(const LoopbackReceiver&) = delete;
  LoopbackReceiver& operator=(const LoopbackReceiver&) = delete;

  int port() const { return listeningPort; }

  // Waits for a request whose query has "code" or "error", answers the browser, and returns the
  // query parameters. Throws std::runtime_error after the timeout.
  std::map<std::string, std::string> waitForRedirect(int timeoutSeconds);

private:
  SocketHandle socketDescriptor = invalidSocket;
  int listeningPort = 0;
};

// Splits "a=1&b=x%20y" into decoded parameters; exposed for tests.
std::map<std::string, std::string> parseQueryString(const std::string& query);

}  // namespace email_cleaner
