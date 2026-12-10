#include "email_cleaner/provider_factory.hpp"

#include <stdexcept>

#include "email_cleaner/imap_mail_provider.hpp"
#include "email_cleaner/microsoft_authenticator.hpp"
#include "email_cleaner/tls_transport.hpp"

namespace email_cleaner {

namespace {

constexpr const char* microsoftImapScopes = "https://outlook.office.com/IMAP.AccessAsUser.All offline_access";

// Owns the sign-in object together with the provider that uses it.
class OutlookImapProvider : public ImapMailProvider {
public:
  OutlookImapProvider(const AccountSettings& account, ImapServerSettings serverSettings,
                      std::unique_ptr<MicrosoftAuthenticator> authenticator)
    : ImapMailProvider(account, std::move(serverSettings), *authenticator,
                       [] { return std::make_unique<TlsTransport>(); }),
      authenticator(std::move(authenticator)) {}

private:
  std::unique_ptr<MicrosoftAuthenticator> authenticator;
};

}  // namespace

std::unique_ptr<MailProvider> createMailProvider(const HttpClient& httpClient, const Settings& settings,
                                                 const AccountSettings& account) {
  if (account.provider == "outlook") {
    ImapServerSettings serverSettings;
    serverSettings.host = account.providerSettings.value("host", std::string("outlook.office365.com"));
    serverSettings.port = account.providerSettings.value("port", 993);
    const std::string scopes = account.providerSettings.value("scopes", std::string(microsoftImapScopes));
    auto authenticator = std::make_unique<MicrosoftAuthenticator>(httpClient, settings.microsoft,
                                                                  settings.tokenCacheDirectory, account, scopes);
    return std::make_unique<OutlookImapProvider>(account, std::move(serverSettings), std::move(authenticator));
  }
  throw std::runtime_error("Account \"" + account.name + "\" uses provider \"" + account.provider +
                           "\", which is not supported yet. Supported providers: outlook");
}

}  // namespace email_cleaner
