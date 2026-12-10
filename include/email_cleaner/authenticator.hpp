#pragma once

#include <filesystem>
#include <string>

#include "email_cleaner/http_client.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// Signs in to one Microsoft account with the OAuth 2.0 device code flow and caches the
// refresh token on disk so later runs do not need a new sign-in.
class Authenticator {
public:
  Authenticator(const HttpClient& httpClient, const Settings& settings, const AccountSettings& account);

  // Returns a valid access token, refreshing or signing in as needed.
  std::string acquireAccessToken();

private:
  std::string refreshAccessToken(const std::string& refreshToken);
  std::string signInWithDeviceCode();
  std::string storeTokensFromResponse(const std::string& responseBody);
  std::filesystem::path tokenCachePath() const;

  const HttpClient& httpClient;
  const Settings& settings;
  const AccountSettings& account;
};

}  // namespace email_cleaner
