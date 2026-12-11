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
// IMAP passwords are filed under the account's internal name, which never changes, so editing
// the email address or user name does not lose the password.
struct KeychainLocation {
  std::string service;
  std::string account;
};
KeychainLocation keychainLocationForAccount(const AccountSettings& account);

// Reads the account's saved secret; empty when there is none. A password saved by an earlier
// version (filed under the user name or email address) is found and moved to the current place.
std::string readAccountSecret(const AccountSettings& account);

// Saves the account's secret; an empty secret removes it, including copies in older places.
void saveAccountSecret(const AccountSettings& account, const std::string& secret);

std::unique_ptr<MailProvider> createMailProvider(const HttpClient& httpClient, const Settings& settings,
                                                 const AccountSettings& account);

}  // namespace email_cleaner
