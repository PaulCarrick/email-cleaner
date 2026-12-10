#pragma once

#include <filesystem>
#include <string>

#include "email_cleaner/access_token_source.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// Signs in to one Microsoft account (Outlook.com or Microsoft 365) with the OAuth 2.0 device
// code flow and caches the refresh token on disk so later runs do not need a new sign-in.
class MicrosoftAuthenticator : public AccessTokenSource {
public:
  MicrosoftAuthenticator(const HttpClient& httpClient, const MicrosoftSettings& microsoftSettings,
                         std::filesystem::path tokenCacheDirectory, const AccountSettings& account, std::string scopes);

  std::string accessToken(bool forceRefresh) override;

private:
  std::string refreshAccessToken(const std::string& refreshToken);
  std::string signInWithDeviceCode();
  std::string storeTokensFromResponse(const std::string& responseBody);
  std::filesystem::path tokenCachePath() const;
  std::string authorityUrl(const std::string& endpoint) const;

  const HttpClient& httpClient;
  const MicrosoftSettings& microsoftSettings;
  std::filesystem::path tokenCacheDirectory;
  const AccountSettings& account;
  std::string scopes;
  std::string cachedAccessToken;
};

}  // namespace email_cleaner
