#pragma once

#include <filesystem>
#include <string>

namespace email_cleaner {

// Passwords, sign-in tokens and API keys, kept in secrets.json in Email Cleaner's folder
// (~/.config/email-cleaner, or %APPDATA%\Email Cleaner on Windows), a file only the user's own
// account can read or write (like the sign-in files of command-line tools
// such as gh). Unlike the macOS Keychain it never asks for a password after setup. Secrets are
// filed by a service name and an account name. Safe to use from several processes at once.

// Returns the secret, or an empty string when none is saved.
std::string readSecret(const std::string& service, const std::string& account);

// Saves the secret; an empty secret removes it.
void writeSecret(const std::string& service, const std::string& account, const std::string& secret);
void deleteSecret(const std::string& service, const std::string& account);

// Whether secrets saved in the Keychain by earlier versions have been copied over.
bool secretsMigratedFromKeychain();
void markSecretsMigratedFromKeychain();

// The file's location; EMAIL_CLEANER_SECRETS_PATH overrides it (used by tests).
std::filesystem::path secretStorePath();

}  // namespace email_cleaner
