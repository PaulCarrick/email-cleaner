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
};

// A mail account reached over IMAP with OAuth (XOAUTH2) sign-in. Outlook.com, Microsoft 365,
// Gmail and iCloud all speak IMAP, so each vendor only differs in server and sign-in.
class ImapMailProvider : public MailProvider {
public:
  using TransportFactory = std::function<std::unique_ptr<LineTransport>()>;

  ImapMailProvider(const AccountSettings& account, ImapServerSettings serverSettings,
                   AccessTokenSource& accessTokenSource, TransportFactory transportFactory);

  const std::string& accountName() const override;
  std::string connect() override;
  std::vector<MailFolder> listFolders() override;
  std::vector<EmailMessage> listMessages(const MailFolder& folder) override;
  MailFolder ensureTopLevelFolder(const std::string& displayName) override;
  MailFolder deletedItemsFolder() override;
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
    std::string headerSection;
    std::string bodySection;
    std::string fullMessage;
  };

  void openSession(bool forceTokenRefresh);
  // Runs an operation, reconnecting once if the server dropped the connection.
  template <typename Operation>
  auto withReconnect(Operation operation) -> decltype(operation());

  // Selects a mailbox and returns its UIDVALIDITY. readOnly uses EXAMINE.
  std::uint32_t selectMailbox(const std::string& mailbox, bool readOnly);
  std::vector<FetchedMessage> fetchMessages(const std::string& uniqueIdentifierSet, const std::string& items);
  std::vector<std::uint32_t> searchUniqueIdentifiers(const std::string& criteria);
  std::string fetchMessageIdentifierHeader(std::uint32_t uniqueIdentifier);
  // Finds a message by its Message-ID header in a mailbox, returning the newest matching UID.
  std::optional<std::uint32_t> findByMessageIdentifierHeader(const std::string& mailbox,
                                                               const std::string& messageIdentifierHeader);
  EmailMessage toEmailMessage(const FetchedMessage& fetched, const MailFolder& folder,
                              std::uint32_t uniqueIdentifierValidity) const;
  const std::vector<MailFolder>& folders();

  const AccountSettings& account;
  ImapServerSettings serverSettings;
  AccessTokenSource& accessTokenSource;
  TransportFactory transportFactory;
  std::unique_ptr<ImapConnection> connection;
  std::string selectedMailbox;
  bool selectedReadOnly = true;
  std::uint32_t selectedUniqueIdentifierValidity = 0;
  std::optional<std::vector<MailFolder>> cachedFolders;
};

}  // namespace email_cleaner
