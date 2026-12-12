#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "email_cleaner/access_token_source.hpp"
#include "email_cleaner/imap_connection.hpp"
#include "email_cleaner/imap_protocol.hpp"
#include "email_cleaner/mail_provider.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

struct ImapServerSettings {
  std::string host;
  int port = 993;
  std::string userName;
};

// A mail account reached over IMAP. Outlook.com, Microsoft 365, Gmail and iCloud all speak IMAP,
// so each vendor only differs in its server and how it signs in.
class ImapMailProvider : public MailProvider {
public:
  using TransportFactory = std::function<std::unique_ptr<LineTransport>()>;
  // Signs in on a freshly opened connection. retrying is true on the second attempt after the
  // server refused the first, so OAuth sign-in can fetch a new token.
  using SignIn = std::function<void(ImapConnection& connection, const std::string& userName, bool retrying)>;

  ImapMailProvider(const AccountSettings& account, ImapServerSettings serverSettings, SignIn signIn,
                   TransportFactory transportFactory);

  // Sign-in methods for the constructor.
  static SignIn oauthSignIn(AccessTokenSource& accessTokenSource);
  static SignIn passwordSignIn(std::function<std::string()> passwordSource);

  const std::string& accountName() const override;
  std::string connect() override;
  std::vector<MailFolder> listFolders() override;
  std::vector<EmailMessage> listMessages(const MailFolder& folder) override;
  std::vector<EmailMessage> listMessagesBetween(const MailFolder& folder, std::chrono::sys_seconds start,
                                                std::chrono::sys_seconds end) override;
  std::optional<std::chrono::sys_seconds> oldestMessageTime(const MailFolder& folder) override;
  MailFolder ensureTopLevelFolder(const std::string& displayName) override;
  MailFolder deletedItemsFolder() override;
  MailFolder archiveFolder() override;
  MailFolder junkFolder() override;
  std::string moveMessage(const std::string& messageIdentifier, const MailFolder& destination) override;
  std::string exportRawMessage(const std::string& messageIdentifier) override;
  std::string importRawMessage(const MailFolder& destination, const std::string& rawMessage, bool isRead,
                               std::chrono::sys_seconds receivedTime) override;
  std::optional<EmailMessage> findMessage(const std::string& messageIdentifier,
                                          const std::string& folderIdentifier) override;
  std::optional<MailFolder> findFolder(const std::string& folderIdentifier) override;

private:
  struct FetchedMessage {
    std::uint32_t uniqueIdentifier = 0;
    std::vector<std::string> flags;
    std::string internalDate;
    std::string serverMessageKey;
    std::string headerSection;
    std::string bodySection;
    std::string fullMessage;
  };

  void openSession(bool retrying);
  // Runs an operation, reconnecting once if the server dropped the connection.
  template <typename Operation>
  auto withReconnect(Operation operation) -> decltype(operation());

  // Selects a mailbox and returns its UIDVALIDITY. readOnly uses EXAMINE.
  std::uint32_t selectMailbox(const std::string& mailbox, bool readOnly);
  std::vector<EmailMessage> listMatchingMessages(const MailFolder& folder, const std::string& searchCriteria);
  std::vector<FetchedMessage> fetchMessages(const std::string& uniqueIdentifierSet, const std::string& items);
  std::vector<std::uint32_t> searchUniqueIdentifiers(const std::string& criteria);
  std::string fetchMessageIdentifierHeader(std::uint32_t uniqueIdentifier);
  // Finds a message by its Message-ID header in a mailbox, returning the newest matching UID.
  std::optional<std::uint32_t> findByMessageIdentifierHeader(const std::string& mailbox,
                                                               const std::string& messageIdentifierHeader);
  EmailMessage toEmailMessage(const FetchedMessage& fetched, const MailFolder& folder,
                              std::uint32_t uniqueIdentifierValidity) const;
  const std::vector<MailFolder>& folders();
  // The folder with this special use, else the first with one of these names, else a new
  // top-level folder with the first name.
  MailFolder specialFolder(const std::string& specialUse, const std::vector<std::string>& names);

  const AccountSettings& account;
  ImapServerSettings serverSettings;
  SignIn signIn;
  TransportFactory transportFactory;
  std::unique_ptr<ImapConnection> connection;
  std::string selectedMailbox;
  bool selectedReadOnly = true;
  std::uint32_t selectedUniqueIdentifierValidity = 0;
  std::size_t selectedMessageCount = 0;
  std::optional<std::vector<MailFolder>> cachedFolders;
};

}  // namespace email_cleaner
