#pragma once

#include <string>

namespace email_cleaner {

// Reads a password stored in the macOS Keychain as a generic password with this service and
// account. Throws std::runtime_error when it is missing or the Keychain is unavailable.
std::string readPasswordFromKeychain(const std::string& service, const std::string& account);

// Like readPasswordFromKeychain, but returns an empty string when nothing is stored.
std::string readPasswordFromKeychainIfPresent(const std::string& service, const std::string& account);

// Stores (or replaces) a generic password in the macOS Keychain.
void writePasswordToKeychain(const std::string& service, const std::string& account, const std::string& password);

// Removes a generic password from the macOS Keychain; does nothing when it is not there.
void deletePasswordFromKeychain(const std::string& service, const std::string& account);

}  // namespace email_cleaner
