#include "email_cleaner/provider_factory.hpp"

#include <cstdlib>
#include <stdexcept>
#include <vector>

#include "email_cleaner/google_authenticator.hpp"
#include "email_cleaner/imap_mail_provider.hpp"
#include "email_cleaner/keychain.hpp"
#include "email_cleaner/secret_store.hpp"
#include "email_cleaner/microsoft_authenticator.hpp"
#include "email_cleaner/tls_transport.hpp"

namespace email_cleaner {

namespace {

constexpr const char* microsoftImapScopes = "https://outlook.office.com/IMAP.AccessAsUser.All offline_access";
constexpr const char* defaultKeychainService = "email-cleaner";

// Keeps the sign-in object alive as long as the provider that uses it.
class ImapProviderWithSignIn : public ImapMailProvider {
public:
  ImapProviderWithSignIn(const AccountSettings& account, ImapServerSettings serverSettings,
                         std::unique_ptr<AccessTokenSource> accessTokenSource)
    : ImapMailProvider(account, std::move(serverSettings), ImapMailProvider::oauthSignIn(*accessTokenSource),
                       [] { return std::make_unique<TlsTransport>(); }),
      accessTokenSource(std::move(accessTokenSource)) {}

private:
  std::unique_ptr<AccessTokenSource> accessTokenSource;
};

ImapServerSettings readServerSettings(const AccountSettings& account, const std::string& defaultHost) {
  ImapServerSettings serverSettings;
  serverSettings.host = account.providerSettings.value("host", defaultHost);
  serverSettings.port = account.providerSettings.value("port", 993);
  serverSettings.userName = account.providerSettings.value("userName", account.emailAddress);
  if (serverSettings.host.empty()) {
    throw std::runtime_error("Account \"" + account.name + "\" needs providerSettings.host");
  }
  return serverSettings;
}

// Password from an environment variable when one is named, otherwise from the secrets file.
std::function<std::string()> passwordSourceFor(const AccountSettings& account, const ImapServerSettings& server) {
  const std::string environmentVariable = account.providerSettings.value("passwordEnvironmentVariable", std::string());
  if (!environmentVariable.empty()) {
    return [environmentVariable, accountName = account.name] {
      const char* password = std::getenv(environmentVariable.c_str());
      if (password == nullptr || *password == '\0') {
        throw std::runtime_error("Environment variable " + environmentVariable + " with the password for \"" +
                                 accountName + "\" is not set");
      }
      return std::string(password);
    };
  }
  (void)server;
  return [account] {
    const std::string password = readAccountSecret(account);
    if (password.empty()) {
      throw std::runtime_error("No password is saved for " + account.emailAddress +
                               ". Enter it in the account's Password field in Email Cleaner and save.");
    }
    return password;
  };
}

}  // namespace

KeychainLocation keychainLocationForAccount(const AccountSettings& account) {
  if (account.provider == "outlook") {
    return {MicrosoftAuthenticator::keychainService, account.emailAddress};
  }
  if (account.provider == "gmail") {
    return {GoogleAuthenticator::keychainService, account.emailAddress};
  }
  return {account.providerSettings.value("keychainService", std::string(defaultKeychainService)), account.name};
}

namespace {

// Places where earlier versions filed an IMAP password in the Keychain.
std::vector<KeychainLocation> legacyKeychainLocations(const AccountSettings& account) {
  if (account.provider == "outlook" || account.provider == "gmail") {
    return {};
  }
  const auto current = keychainLocationForAccount(account);
  std::vector<KeychainLocation> locations;
  for (const auto& legacyAccount :
       {account.providerSettings.value("userName", account.emailAddress), account.emailAddress}) {
    if (legacyAccount != current.account) {
      locations.push_back({current.service, legacyAccount});
    }
  }
  return locations;
}

}  // namespace

std::string readAccountSecret(const AccountSettings& account) {
  const auto location = keychainLocationForAccount(account);
  return readSecret(location.service, location.account);
}

void saveAccountSecret(const AccountSettings& account, const std::string& secret) {
  const auto location = keychainLocationForAccount(account);
  writeSecret(location.service, location.account, secret);
}

std::size_t migrateSecretsFromKeychain(const Settings& settings) {
  if (secretsMigratedFromKeychain()) {
    return 0;
  }
  std::size_t movedCount = 0;
  const auto moveSecret = [&](const KeychainLocation& from, const KeychainLocation& to) {
    const std::string secret = readPasswordFromKeychainIfPresent(from.service, from.account);
    if (secret.empty()) {
      return;
    }
    if (readSecret(to.service, to.account).empty()) {
      writeSecret(to.service, to.account, secret);
      ++movedCount;
    }
    deletePasswordFromKeychain(from.service, from.account);
  };
  for (const auto& account : settings.accounts) {
    const auto location = keychainLocationForAccount(account);
    moveSecret(location, location);
    for (const auto& legacy : legacyKeychainLocations(account)) {
      moveSecret(legacy, location);
    }
  }
  moveSecret({geminiKeychainService, geminiKeychainAccount}, {geminiKeychainService, geminiKeychainAccount});
  moveSecret({googleClientSecretKeychainService, googleClientSecretKeychainAccount},
             {googleClientSecretKeychainService, googleClientSecretKeychainAccount});
  markSecretsMigratedFromKeychain();
  return movedCount;
}

std::unique_ptr<MailProvider> createMailProvider(const HttpClient& httpClient, const Settings& settings,
                                                 const AccountSettings& account) {
  if (account.provider == "outlook") {
    auto serverSettings = readServerSettings(account, "outlook.office365.com");
    const std::string scopes = account.providerSettings.value("scopes", std::string(microsoftImapScopes));
    auto authenticator = std::make_unique<MicrosoftAuthenticator>(httpClient, settings.microsoft, account, scopes);
    return std::make_unique<ImapProviderWithSignIn>(account, std::move(serverSettings), std::move(authenticator));
  }
  if (account.provider == "gmail") {
    auto serverSettings = readServerSettings(account, "imap.gmail.com");
    // Google's sign-in is for the email address, so that is always the IMAP user name.
    serverSettings.userName = account.emailAddress;
    auto authenticator = std::make_unique<GoogleAuthenticator>(httpClient, settings.google, account);
    return std::make_unique<ImapProviderWithSignIn>(account, std::move(serverSettings), std::move(authenticator));
  }
  if (account.provider == "imap") {
    auto serverSettings = readServerSettings(account, "");
    auto passwordSource = passwordSourceFor(account, serverSettings);
    return std::make_unique<ImapMailProvider>(account, std::move(serverSettings),
                                              ImapMailProvider::passwordSignIn(std::move(passwordSource)),
                                              [] { return std::make_unique<TlsTransport>(); });
  }
  throw std::runtime_error("Account \"" + account.name + "\" uses provider \"" + account.provider +
                           "\", which is not supported yet. Supported providers: outlook, gmail, imap");
}

}  // namespace email_cleaner
