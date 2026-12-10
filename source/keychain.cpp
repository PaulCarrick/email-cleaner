#include "email_cleaner/keychain.hpp"

#include <stdexcept>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#endif

namespace email_cleaner {

#ifdef __APPLE__

namespace {

CFStringRef makeString(const std::string& text) {
  return CFStringCreateWithBytes(kCFAllocatorDefault, reinterpret_cast<const UInt8*>(text.data()),
                                 static_cast<CFIndex>(text.size()), kCFStringEncodingUTF8, false);
}

}  // namespace

std::string readPasswordFromKeychain(const std::string& service, const std::string& account) {
  CFStringRef serviceString = makeString(service);
  CFStringRef accountString = makeString(account);
  const void* keys[] = {kSecClass, kSecAttrService, kSecAttrAccount, kSecReturnData, kSecMatchLimit};
  const void* values[] = {kSecClassGenericPassword, serviceString, accountString, kCFBooleanTrue, kSecMatchLimitOne};
  CFDictionaryRef query = CFDictionaryCreate(kCFAllocatorDefault, keys, values, 5, &kCFTypeDictionaryKeyCallBacks,
                                             &kCFTypeDictionaryValueCallBacks);
  CFTypeRef result = nullptr;
  const OSStatus status = SecItemCopyMatching(query, &result);
  CFRelease(query);
  CFRelease(serviceString);
  CFRelease(accountString);

  if (status != errSecSuccess || result == nullptr) {
    throw std::runtime_error("No Keychain password for service \"" + service + "\" and account \"" + account +
                             "\". Add it with: security add-generic-password -s \"" + service + "\" -a \"" + account +
                             "\" -w");
  }
  const auto data = static_cast<CFDataRef>(result);
  std::string password(reinterpret_cast<const char*>(CFDataGetBytePtr(data)),
                       static_cast<std::size_t>(CFDataGetLength(data)));
  CFRelease(result);
  return password;
}

#else

std::string readPasswordFromKeychain(const std::string&, const std::string&) {
  throw std::runtime_error("The Keychain is only available on macOS; use passwordEnvironmentVariable instead");
}

#endif

}  // namespace email_cleaner
