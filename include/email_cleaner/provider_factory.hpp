#pragma once

#include <memory>
#include <string>

#include "email_cleaner/http_client.hpp"
#include "email_cleaner/mail_provider.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// Creates the provider named in the account's "provider" setting. New vendors are added here.
// Where an account's secret is filed (in the secrets file, and in the Keychain by earlier
// versions): the password for "imap" accounts, or the sign-in (refresh token) for "outlook" and
// "gmail" accounts. IMAP passwords are filed under the account's internal name, which never
// changes, so editing the email address or user name does not lose the password.
struct KeychainLocation {
  std::string service;
  std::string account;
};
KeychainLocation keychainLocationForAccount(const AccountSettings& account);

// Reads the account's saved secret; empty when there is none.
std::string readAccountSecret(const AccountSettings& account);

// Saves the account's secret; an empty secret removes it.
void saveAccountSecret(const AccountSettings& account, const std::string& secret);

// Copies every secret earlier versions kept in the macOS Keychain into the secrets file and
// removes it from the Keychain. Runs once; macOS may ask to allow access one last time.
// Returns how many secrets were copied.
std::size_t migrateSecretsFromKeychain(const Settings& settings);

std::unique_ptr<MailProvider> createMailProvider(const HttpClient& httpClient, const Settings& settings,
                                                 const AccountSettings& account);

}  // namespace email_cleaner
