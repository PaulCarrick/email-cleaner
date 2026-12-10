#pragma once

#include <memory>
#include <string>

#include "email_cleaner/http_client.hpp"
#include "email_cleaner/mail_provider.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// Creates the provider named in the account's "provider" setting. New vendors are added here.
// Where an account's secret lives in the Keychain: the password for "imap" accounts, or the
// sign-in (refresh token) for "outlook" accounts. Returns the Keychain service and account.
struct KeychainLocation {
  std::string service;
  std::string account;
};
KeychainLocation keychainLocationForAccount(const AccountSettings& account);

std::unique_ptr<MailProvider> createMailProvider(const HttpClient& httpClient, const Settings& settings,
                                                 const AccountSettings& account);

}  // namespace email_cleaner
