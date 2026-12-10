#pragma once

#include <string>

namespace email_cleaner {

// Reads a password stored in the macOS Keychain as a generic password with this service and
// account. Throws std::runtime_error when it is missing or the Keychain is unavailable.
std::string readPasswordFromKeychain(const std::string& service, const std::string& account);

}  // namespace email_cleaner
