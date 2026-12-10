#pragma once

#include <string>

#include "email_cleaner/access_token_source.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// Signs in to one Microsoft account (Outlook.com or Microsoft 365) with the OAuth 2.0 device
// code flow and keeps the refresh token in the macOS Keychain so later runs do not need a new sign-in.
class MicrosoftAuthenticator : public AccessTokenSource {
public:
  MicrosoftAuthenticator(const HttpClient& httpClient, const MicrosoftSettings& microsoftSettings,
                         const AccountSettings& account, std::string scopes);

  // Keychain service under which refresh tokens are stored; the Keychain account is the email address.
  static constexpr const char* keychainService = "email-cleaner-microsoft-sign-in";

  std::string accessToken(bool forceRefresh) override;

private:
  std::string refreshAccessToken(const std::string& refreshToken);
  std::string signInWithDeviceCode();
  std::string storeTokensFromResponse(const std::string& responseBody);
  std::string authorityUrl(const std::string& endpoint) const;

  const HttpClient& httpClient;
  const MicrosoftSettings& microsoftSettings;
  const AccountSettings& account;
  std::string scopes;
  std::string cachedAccessToken;
};

}  // namespace email_cleaner
