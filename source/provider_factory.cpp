#include "email_cleaner/provider_factory.hpp"

#include <cstdlib>
#include <stdexcept>

#include "email_cleaner/imap_mail_provider.hpp"
#include "email_cleaner/keychain.hpp"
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

// Password from an environment variable when one is named, otherwise from the macOS Keychain.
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
  const auto location = keychainLocationForAccount(account);
  (void)server;
  return [location] { return readPasswordFromKeychain(location.service, location.account); };
}

}  // namespace

KeychainLocation keychainLocationForAccount(const AccountSettings& account) {
  if (account.provider == "outlook") {
    return {MicrosoftAuthenticator::keychainService, account.emailAddress};
  }
  return {account.providerSettings.value("keychainService", std::string(defaultKeychainService)),
          account.providerSettings.value("userName", account.emailAddress)};
}

std::unique_ptr<MailProvider> createMailProvider(const HttpClient& httpClient, const Settings& settings,
                                                 const AccountSettings& account) {
  if (account.provider == "outlook") {
    auto serverSettings = readServerSettings(account, "outlook.office365.com");
    const std::string scopes = account.providerSettings.value("scopes", std::string(microsoftImapScopes));
    auto authenticator = std::make_unique<MicrosoftAuthenticator>(httpClient, settings.microsoft, account, scopes);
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
                           "\", which is not supported yet. Supported providers: outlook, imap");
}

}  // namespace email_cleaner
