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

CFMutableDictionaryRef makeQuery(CFStringRef serviceString, CFStringRef accountString) {
  CFMutableDictionaryRef query =
    CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFDictionarySetValue(query, kSecClass, kSecClassGenericPassword);
  CFDictionarySetValue(query, kSecAttrService, serviceString);
  CFDictionarySetValue(query, kSecAttrAccount, accountString);
  return query;
}

}  // namespace

std::string readPasswordFromKeychainIfPresent(const std::string& service, const std::string& account) {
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

  if (status == errSecItemNotFound || (status == errSecSuccess && result == nullptr)) {
    return {};
  }
  if (status != errSecSuccess) {
    throw std::runtime_error("Cannot read the Keychain (error " + std::to_string(status) + ")");
  }
  const auto data = static_cast<CFDataRef>(result);
  std::string password(reinterpret_cast<const char*>(CFDataGetBytePtr(data)),
                       static_cast<std::size_t>(CFDataGetLength(data)));
  CFRelease(result);
  return password;
}

std::string readPasswordFromKeychain(const std::string& service, const std::string& account) {
  std::string password = readPasswordFromKeychainIfPresent(service, account);
  if (password.empty()) {
    throw std::runtime_error("No Keychain password for service \"" + service + "\" and account \"" + account +
                             "\". Add it with: security add-generic-password -s \"" + service + "\" -a \"" + account +
                             "\" -w");
  }
  return password;
}

void deletePasswordFromKeychain(const std::string& service, const std::string& account) {
  CFStringRef serviceString = makeString(service);
  CFStringRef accountString = makeString(account);
  CFMutableDictionaryRef query = makeQuery(serviceString, accountString);
  SecItemDelete(query);
  CFRelease(query);
  CFRelease(serviceString);
  CFRelease(accountString);
}

void writePasswordToKeychain(const std::string& service, const std::string& account, const std::string& password) {
  CFStringRef serviceString = makeString(service);
  CFStringRef accountString = makeString(account);
  CFDataRef passwordData = CFDataCreate(kCFAllocatorDefault, reinterpret_cast<const UInt8*>(password.data()),
                                        static_cast<CFIndex>(password.size()));
  CFMutableDictionaryRef query = makeQuery(serviceString, accountString);

  CFMutableDictionaryRef update =
    CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
  CFDictionarySetValue(update, kSecValueData, passwordData);
  OSStatus status = SecItemUpdate(query, update);
  if (status == errSecItemNotFound) {
    CFDictionarySetValue(query, kSecValueData, passwordData);
    status = SecItemAdd(query, nullptr);
  }
  CFRelease(update);
  CFRelease(query);
  CFRelease(passwordData);
  CFRelease(serviceString);
  CFRelease(accountString);
  if (status != errSecSuccess) {
    throw std::runtime_error("Cannot write to the Keychain (error " + std::to_string(status) + ")");
  }
}

#else

std::string readPasswordFromKeychain(const std::string&, const std::string&) {
  throw std::runtime_error("The Keychain is only available on macOS; use passwordEnvironmentVariable instead");
}

std::string readPasswordFromKeychainIfPresent(const std::string&, const std::string&) {
  return {};
}

void writePasswordToKeychain(const std::string&, const std::string&, const std::string&) {
  throw std::runtime_error("The Keychain is only available on macOS");
}

void deletePasswordFromKeychain(const std::string&, const std::string&) {}

#endif

}  // namespace email_cleaner
