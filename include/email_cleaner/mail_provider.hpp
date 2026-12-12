#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "email_cleaner/email_message.hpp"

namespace email_cleaner {

// One mail account reached through one vendor or platform (Outlook, Gmail, Mac Mail, ...).
// Every vendor implements this interface; nothing else in the program depends on a vendor.
class MailProvider {
public:
  // Called for each message as it is read while listing a folder: the message, how many of the
  // folder's matching messages have been read, and how many there are.
  using ProgressListener = std::function<void(const EmailMessage& message, std::size_t done, std::size_t total)>;

  virtual ~MailProvider() = default;

  void setProgressListener(ProgressListener listener) { progressListener = std::move(listener); }

  virtual const std::string& accountName() const = 0;

  // Connects (signing in when needed) and returns the address of the signed-in mailbox.
  virtual std::string connect() = 0;

  virtual std::vector<MailFolder> listFolders() = 0;
  virtual std::vector<EmailMessage> listMessages(const MailFolder& folder) = 0;

  // Messages received from start (inclusive) to end (exclusive), by day; the server decides the
  // day boundaries, so messages near midnight may land in the neighbouring window.
  virtual std::vector<EmailMessage> listMessagesBetween(const MailFolder& folder, std::chrono::sys_seconds start,
                                                        std::chrono::sys_seconds end) = 0;

  // When the oldest message in the folder arrived, or nothing when the folder is empty.
  virtual std::optional<std::chrono::sys_seconds> oldestMessageTime(const MailFolder& folder) = 0;

  // Returns the top-level folder with this name, creating it when it does not exist.
  virtual MailFolder ensureTopLevelFolder(const std::string& displayName) = 0;

  // The account's deleted-items (trash) folder.
  virtual MailFolder deletedItemsFolder() = 0;

  // Where archived email goes (Gmail: All Mail), created as "Archive" when the account has none.
  virtual MailFolder archiveFolder() = 0;

  // The account's junk (spam) folder, created as "Junk" when the account has none.
  virtual MailFolder junkFolder() = 0;

  // Moves a message to another folder of the same account and returns its new identifier.
  virtual std::string moveMessage(const std::string& messageIdentifier, const MailFolder& destination) = 0;

  // Returns the complete message in RFC 5322 (MIME) form, for copying it to another account.
  virtual std::string exportRawMessage(const std::string& messageIdentifier) = 0;

  // Stores a complete RFC 5322 message in a folder and returns the new message's identifier.
  virtual std::string importRawMessage(const MailFolder& destination, const std::string& rawMessage, bool isRead,
                                       std::chrono::sys_seconds receivedTime) = 0;

  // Returns the message when it is still in the given folder, used by restore.
  virtual std::optional<EmailMessage> findMessage(const std::string& messageIdentifier,
                                                  const std::string& folderIdentifier) = 0;

  // Looks up a folder by identifier, used by restore to move messages back.
  virtual std::optional<MailFolder> findFolder(const std::string& folderIdentifier) = 0;

protected:
  void reportProgress(const EmailMessage& message, std::size_t done, std::size_t total) const {
    if (progressListener) {
      progressListener(message, done, total);
    }
  }

private:
  ProgressListener progressListener;
};

}  // namespace email_cleaner
