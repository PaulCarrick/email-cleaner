#include "email_cleaner/imap_mail_provider.hpp"

#include <algorithm>
#include <sstream>
#include <utility>

#include "email_cleaner/date_windows.hpp"
#include "email_cleaner/mime_parser.hpp"
#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

namespace {

// Small batches keep progress reports steady; each batch is one round trip.
constexpr std::size_t fetchBatchSize = 25;
// Only the start of each message body is read while scanning; attachments usually come later.
constexpr const char* scanFetchItems = "(UID FLAGS INTERNALDATE BODY.PEEK[HEADER] BODY.PEEK[TEXT]<0.65536>)";
// Gmail shows one message under every label it has; X-GM-MSGID identifies the stored message.
constexpr const char* gmailScanFetchItems =
  "(UID FLAGS INTERNALDATE X-GM-MSGID BODY.PEEK[HEADER] BODY.PEEK[TEXT]<0.65536>)";

const std::vector<std::string> specialUseAttributes = {"\\Trash",   "\\Junk",    "\\Sent",     "\\Drafts",
                                                       "\\All",     "\\Archive", "\\Flagged",  "\\Important"};

std::string joinUniqueIdentifiers(const std::vector<std::uint32_t>& uniqueIdentifiers, std::size_t begin,
                                  std::size_t end) {
  std::string joined;
  for (std::size_t index = begin; index < end; ++index) {
    if (!joined.empty()) {
      joined.push_back(',');
    }
    joined += std::to_string(uniqueIdentifiers[index]);
  }
  return joined;
}

// Parses "COPYUID <validity> <source set> <destination set>" or "APPENDUID <validity> <uid>"
// and returns the validity and the last destination UID.
std::optional<std::pair<std::uint32_t, std::uint32_t>> parseUniqueIdentifierCode(const std::string& code) {
  std::istringstream stream(code);
  std::vector<std::string> fields;
  std::string field;
  while (stream >> field) {
    fields.push_back(field);
  }
  if (fields.size() < 2) {
    return std::nullopt;
  }
  std::string destination = fields.back();
  const auto lastSeparator = destination.find_last_of(",:");
  if (lastSeparator != std::string::npos) {
    destination = destination.substr(lastSeparator + 1);
  }
  try {
    return std::make_pair(static_cast<std::uint32_t>(std::stoul(fields.front())),
                          static_cast<std::uint32_t>(std::stoul(destination)));
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

std::optional<std::pair<std::uint32_t, std::uint32_t>> findUniqueIdentifierCode(const ImapResult& result,
                                                                                 const std::string& codeName) {
  if (const auto code = findResponseCode(result.text, codeName)) {
    return parseUniqueIdentifierCode(*code);
  }
  for (const auto& response : result.untaggedResponses) {
    if (const auto code = findResponseCode(response, codeName)) {
      return parseUniqueIdentifierCode(*code);
    }
  }
  return std::nullopt;
}

// Untagged responses can include free text that is not valid IMAP syntax; those are skipped.
std::vector<ImapValue> tryParseImapValues(const std::string& response) {
  try {
    return parseImapValues(response);
  } catch (const std::exception&) {
    return {};
  }
}

}  // namespace

ImapMailProvider::ImapMailProvider(const AccountSettings& account, ImapServerSettings serverSettings, SignIn signIn,
                                   TransportFactory transportFactory)
  : account(account),
    serverSettings(std::move(serverSettings)),
    signIn(std::move(signIn)),
    transportFactory(std::move(transportFactory)) {
  if (this->serverSettings.userName.empty()) {
    this->serverSettings.userName = account.emailAddress;
  }
}

ImapMailProvider::SignIn ImapMailProvider::oauthSignIn(AccessTokenSource& accessTokenSource) {
  return [&accessTokenSource](ImapConnection& connection, const std::string& userName, bool retrying) {
    connection.authenticateWithOauth(userName, accessTokenSource.accessToken(retrying));
  };
}

ImapMailProvider::SignIn ImapMailProvider::passwordSignIn(std::function<std::string()> passwordSource) {
  return [passwordSource = std::move(passwordSource)](ImapConnection& connection, const std::string& userName,
                                                      bool) { connection.login(userName, passwordSource()); };
}

const std::string& ImapMailProvider::accountName() const {
  return account.name;
}

void ImapMailProvider::openSession(bool retrying) {
  connection = std::make_unique<ImapConnection>(transportFactory());
  selectedMailbox.clear();
  connection->open(serverSettings.host, serverSettings.port);
  try {
    signIn(*connection, serverSettings.userName, retrying);
  } catch (const ImapCommandError& error) {
    if (retrying) {
      throw std::runtime_error("Sign-in to \"" + account.name + "\" (" + serverSettings.userName + " at " +
                               serverSettings.host + ") failed: " + error.what());
    }
    // A cached token may have expired; try once more with a fresh one.
    connection->close();
    openSession(true);
  }
}

template <typename Operation>
auto ImapMailProvider::withReconnect(Operation operation) -> decltype(operation()) {
  if (!connection || !connection->isOpen()) {
    openSession(false);
  }
  try {
    return operation();
  } catch (const ConnectionLostError&) {
    openSession(true);
    return operation();
  }
}

std::string ImapMailProvider::connect() {
  withReconnect([] { return 0; });
  if (!connection->hasCapability("UIDPLUS") && !connection->hasCapability("MOVE")) {
    throw std::runtime_error("The IMAP server for \"" + account.name +
                             "\" supports neither MOVE nor UIDPLUS, so messages cannot be moved safely");
  }
  // Sign-in succeeds only for the user name it was given, so this is the signed-in mailbox.
  return serverSettings.userName + " at " + serverSettings.host;
}

std::uint32_t ImapMailProvider::selectMailbox(const std::string& mailbox, bool readOnly) {
  if (mailbox == selectedMailbox && (readOnly || !selectedReadOnly)) {
    return selectedUniqueIdentifierValidity;
  }
  selectedMailbox.clear();
  const auto result = connection->execute(std::string(readOnly ? "EXAMINE " : "SELECT ") + quoteImapString(mailbox));
  std::uint32_t validity = 0;
  selectedMessageCount = 0;
  for (const auto& response : result.untaggedResponses) {
    if (const auto code = findResponseCode(response, "UIDVALIDITY")) {
      validity = static_cast<std::uint32_t>(std::stoul(*code));
    }
    const auto values = tryParseImapValues(response);
    if (values.size() == 3 && values[2].isAtom("EXISTS")) {
      selectedMessageCount = static_cast<std::size_t>(std::stoul(values[1].text));
    }
  }
  selectedMailbox = mailbox;
  selectedReadOnly = readOnly;
  selectedUniqueIdentifierValidity = validity;
  return validity;
}

std::vector<std::uint32_t> ImapMailProvider::searchUniqueIdentifiers(const std::string& criteria) {
  const auto result = connection->execute("UID SEARCH " + criteria);
  std::vector<std::uint32_t> uniqueIdentifiers;
  for (const auto& response : result.untaggedResponses) {
    const auto values = tryParseImapValues(response);
    if (values.size() >= 2 && values[1].isAtom("SEARCH")) {
      for (std::size_t index = 2; index < values.size(); ++index) {
        uniqueIdentifiers.push_back(static_cast<std::uint32_t>(std::stoul(values[index].text)));
      }
    }
  }
  std::sort(uniqueIdentifiers.begin(), uniqueIdentifiers.end());
  return uniqueIdentifiers;
}

std::vector<ImapMailProvider::FetchedMessage> ImapMailProvider::fetchMessages(const std::string& uniqueIdentifierSet,
                                                                             const std::string& items) {
  const auto result = connection->execute("UID FETCH " + uniqueIdentifierSet + " " + items);
  std::vector<FetchedMessage> fetchedMessages;
  for (const auto& response : result.untaggedResponses) {
    const auto values = tryParseImapValues(response);
    if (values.size() < 4 || !values[2].isAtom("FETCH") || values[3].kind != ImapValue::Kind::List) {
      continue;
    }
    FetchedMessage fetched;
    const auto& attributes = values[3].items;
    for (std::size_t index = 0; index + 1 < attributes.size(); index += 2) {
      const std::string name = toUpperCase(attributes[index].text);
      const ImapValue& value = attributes[index + 1];
      if (name == "UID") {
        fetched.uniqueIdentifier = static_cast<std::uint32_t>(std::stoul(value.text));
      } else if (name == "FLAGS") {
        for (const auto& flag : value.items) {
          fetched.flags.push_back(flag.text);
        }
      } else if (name == "INTERNALDATE") {
        fetched.internalDate = value.text;
      } else if (name == "X-GM-MSGID") {
        fetched.serverMessageKey = value.text;
      } else if (name.rfind("BODY[HEADER", 0) == 0) {
        fetched.headerSection = value.text;
      } else if (name.rfind("BODY[TEXT]", 0) == 0) {
        fetched.bodySection = value.text;
      } else if (name == "BODY[]") {
        fetched.fullMessage = value.text;
      }
    }
    if (fetched.uniqueIdentifier != 0) {
      fetchedMessages.push_back(std::move(fetched));
    }
  }
  return fetchedMessages;
}

EmailMessage ImapMailProvider::toEmailMessage(const FetchedMessage& fetched, const MailFolder& folder,
                                              std::uint32_t uniqueIdentifierValidity) const {
  const ParsedEmail parsed = parseEmail(fetched.headerSection, fetched.bodySection);
  EmailMessage message;
  message.identifier = ImapMessageReference{folder.identifier, uniqueIdentifierValidity, fetched.uniqueIdentifier}.encode();
  message.accountName = account.name;
  message.folderIdentifier = folder.identifier;
  message.folderPath = folder.displayPath;
  message.internetMessageIdentifier = parsed.messageIdentifier;
  message.senderAddress = parsed.senderAddress;
  message.senderName = parsed.senderName;
  message.recipients = parsed.recipients;
  message.hasAttachments = parsed.hasAttachments;
  message.subject = parsed.subject;
  message.bodyText = parsed.bodyText;
  if (!fetched.internalDate.empty()) {
    message.receivedTime = parseInternalDate(fetched.internalDate);
  }
  message.serverMessageKey = fetched.serverMessageKey;
  message.isRead = std::any_of(fetched.flags.begin(), fetched.flags.end(),
                               [](const std::string& flag) { return toLowerCase(flag) == "\\seen"; });
  message.isFlagged = std::any_of(fetched.flags.begin(), fetched.flags.end(),
                                  [](const std::string& flag) { return toLowerCase(flag) == "\\flagged"; });
  return message;
}

const std::vector<MailFolder>& ImapMailProvider::folders() {
  if (cachedFolders) {
    return *cachedFolders;
  }
  const auto result = connection->execute("LIST \"\" \"*\"");
  std::vector<MailFolder> listedFolders;
  for (const auto& response : result.untaggedResponses) {
    const auto values = tryParseImapValues(response);
    if (values.size() < 5 || !values[1].isAtom("LIST") || values[2].kind != ImapValue::Kind::List) {
      continue;
    }
    bool selectable = true;
    std::string specialUse;
    for (const auto& attribute : values[2].items) {
      const std::string lowerAttribute = toLowerCase(attribute.text);
      if (lowerAttribute == "\\noselect" || lowerAttribute == "\\nonexistent") {
        selectable = false;
      }
      for (const auto& candidate : specialUseAttributes) {
        if (lowerAttribute == toLowerCase(candidate)) {
          specialUse = candidate;
        }
      }
    }
    if (!selectable) {
      continue;
    }
    const std::string delimiter = values[3].kind == ImapValue::Kind::Nil ? std::string() : values[3].text;
    const std::string mailbox = values[4].text;
    MailFolder folder;
    folder.identifier = mailbox;
    folder.displayPath = mailbox;
    folder.topLevelName = mailbox;
    if (!delimiter.empty()) {
      const auto firstDelimiter = mailbox.find(delimiter);
      if (firstDelimiter != std::string::npos) {
        folder.topLevelName = mailbox.substr(0, firstDelimiter);
      }
      if (delimiter != "/") {
        std::string path;
        std::size_t position = 0;
        std::size_t next = 0;
        while ((next = mailbox.find(delimiter, position)) != std::string::npos) {
          path += mailbox.substr(position, next - position) + "/";
          position = next + delimiter.size();
        }
        folder.displayPath = path + mailbox.substr(position);
      }
    }
    folder.specialUse = specialUse;
    listedFolders.push_back(std::move(folder));
  }
  cachedFolders = std::move(listedFolders);
  return *cachedFolders;
}

std::vector<MailFolder> ImapMailProvider::listFolders() {
  return withReconnect([this] { return folders(); });
}

std::vector<EmailMessage> ImapMailProvider::listMatchingMessages(const MailFolder& folder,
                                                                const std::string& searchCriteria) {
  return withReconnect([&] {
    const std::uint32_t validity = selectMailbox(folder.identifier, true);
    const auto uniqueIdentifiers = searchUniqueIdentifiers(searchCriteria);
    const char* fetchItems = connection->hasCapability("X-GM-EXT-1") ? gmailScanFetchItems : scanFetchItems;
    std::vector<EmailMessage> messages;
    for (std::size_t begin = 0; begin < uniqueIdentifiers.size(); begin += fetchBatchSize) {
      const std::size_t end = std::min(begin + fetchBatchSize, uniqueIdentifiers.size());
      for (const auto& fetched : fetchMessages(joinUniqueIdentifiers(uniqueIdentifiers, begin, end), fetchItems)) {
        messages.push_back(toEmailMessage(fetched, folder, validity));
        reportProgress(messages.back(), messages.size(), uniqueIdentifiers.size());
      }
    }
    return messages;
  });
}

std::vector<EmailMessage> ImapMailProvider::listMessages(const MailFolder& folder) {
  return listMatchingMessages(folder, "ALL");
}

std::vector<EmailMessage> ImapMailProvider::listMessagesBetween(const MailFolder& folder,
                                                                std::chrono::sys_seconds start,
                                                                std::chrono::sys_seconds end) {
  return listMatchingMessages(folder, "SINCE " + formatImapSearchDate(start) + " BEFORE " + formatImapSearchDate(end));
}

std::optional<std::chrono::sys_seconds> ImapMailProvider::oldestMessageTime(const MailFolder& folder) {
  return withReconnect([&]() -> std::optional<std::chrono::sys_seconds> {
    // Reselect so the message count is current.
    selectedMailbox.clear();
    selectMailbox(folder.identifier, true);
    if (selectedMessageCount == 0) {
      return std::nullopt;
    }
    // Sequence number 1 is the message that arrived in the folder first; INTERNALDATE is when.
    const auto result = connection->execute("FETCH 1 (INTERNALDATE)");
    std::optional<std::chrono::sys_seconds> oldest;
    for (const auto& response : result.untaggedResponses) {
      const auto values = tryParseImapValues(response);
      if (values.size() < 4 || !values[2].isAtom("FETCH") || values[3].kind != ImapValue::Kind::List) {
        continue;
      }
      const auto& attributes = values[3].items;
      for (std::size_t index = 0; index + 1 < attributes.size(); index += 2) {
        if (attributes[index].isAtom("INTERNALDATE")) {
          const auto time = parseInternalDate(attributes[index + 1].text);
          if (!oldest || time < *oldest) {
            oldest = time;
          }
        }
      }
    }
    return oldest;
  });
}

MailFolder ImapMailProvider::ensureTopLevelFolder(const std::string& displayName) {
  return withReconnect([&] {
    for (const auto& folder : folders()) {
      if (folder.identifier == displayName) {
        return folder;
      }
    }
    connection->execute("CREATE " + quoteImapString(displayName));
    try {
      connection->execute("SUBSCRIBE " + quoteImapString(displayName));
    } catch (const ImapCommandError&) {
      // Subscribing only affects visibility in some clients.
    }
    cachedFolders.reset();
    for (const auto& folder : folders()) {
      if (folder.identifier == displayName) {
        return folder;
      }
    }
    throw std::runtime_error("Created folder \"" + displayName + "\" in \"" + account.name + "\" but cannot find it");
  });
}

MailFolder ImapMailProvider::deletedItemsFolder() {
  return withReconnect([&] {
    const auto& allFolders = folders();
    for (const auto& folder : allFolders) {
      if (folder.specialUse == "\\Trash") {
        return folder;
      }
    }
    for (const char* name : {"Deleted Items", "Deleted Messages", "Trash"}) {
      for (const auto& folder : allFolders) {
        if (toLowerCase(folder.identifier) == toLowerCase(name)) {
          return folder;
        }
      }
    }
    throw std::runtime_error("Cannot find the deleted-items folder in \"" + account.name + "\"");
  });
}

MailFolder ImapMailProvider::specialFolder(const std::string& specialUse, const std::vector<std::string>& names) {
  return withReconnect([&] {
    for (const auto& folder : folders()) {
      if (folder.specialUse == specialUse) {
        return folder;
      }
    }
    for (const auto& name : names) {
      for (const auto& folder : folders()) {
        if (toLowerCase(folder.displayPath) == toLowerCase(name)) {
          return folder;
        }
      }
    }
    return ensureTopLevelFolder(names.front());
  });
}

MailFolder ImapMailProvider::archiveFolder() {
  // Gmail has no Archive folder: archiving means keeping the email only in All Mail.
  for (const auto& folder : withReconnect([this] { return folders(); })) {
    if (folder.specialUse == "\\All") {
      return folder;
    }
  }
  return specialFolder("\\Archive", {"Archive", "Archives"});
}

MailFolder ImapMailProvider::junkFolder() {
  return specialFolder("\\Junk", {"Junk", "Junk Email", "Spam", "Bulk Mail"});
}

std::string ImapMailProvider::fetchMessageIdentifierHeader(std::uint32_t uniqueIdentifier) {
  const auto fetched = fetchMessages(std::to_string(uniqueIdentifier), "(UID BODY.PEEK[HEADER.FIELDS (MESSAGE-ID)])");
  if (fetched.empty()) {
    throw std::runtime_error("Message no longer exists in \"" + selectedMailbox + "\"");
  }
  return parseEmail(fetched.front().headerSection, {}).messageIdentifier;
}

std::optional<std::uint32_t> ImapMailProvider::findByMessageIdentifierHeader(const std::string& mailbox,
                                                                             const std::string& messageIdentifierHeader) {
  if (messageIdentifierHeader.empty()) {
    return std::nullopt;
  }
  selectMailbox(mailbox, true);
  const auto matches = searchUniqueIdentifiers("HEADER Message-ID " + quoteImapString(messageIdentifierHeader));
  if (matches.empty()) {
    return std::nullopt;
  }
  return matches.back();
}

std::string ImapMailProvider::moveMessage(const std::string& messageIdentifier, const MailFolder& destination) {
  return withReconnect([&] {
    const auto reference = ImapMessageReference::decode(messageIdentifier);
    const std::uint32_t validity = selectMailbox(reference.mailbox, false);
    if (validity != reference.uniqueIdentifierValidity) {
      throw std::runtime_error("Folder \"" + reference.mailbox + "\" was rebuilt on the server; message not moved");
    }
    const std::string messageIdentifierHeader = fetchMessageIdentifierHeader(reference.uniqueIdentifier);
    const std::string uniqueIdentifierText = std::to_string(reference.uniqueIdentifier);

    // Gmail's All Mail holds every message; moving out of it would delete the message, so a
    // message there (archived) is brought back by adding the destination label (a copy).
    // (Moves out of All Mail only happen when moving back, after the folders were listed.)
    bool fromAllMail = false;
    if (cachedFolders) {
      for (const auto& folder : *cachedFolders) {
        if (folder.identifier == reference.mailbox && folder.specialUse == "\\All") {
          fromAllMail = true;
        }
      }
    }
    if (fromAllMail) {
      selectMailbox(reference.mailbox, false);
    }

    ImapResult result;
    if (fromAllMail) {
      result = connection->execute("UID COPY " + uniqueIdentifierText + " " + quoteImapString(destination.identifier));
    } else if (connection->hasCapability("MOVE")) {
      result = connection->execute("UID MOVE " + uniqueIdentifierText + " " + quoteImapString(destination.identifier));
    } else {
      result = connection->execute("UID COPY " + uniqueIdentifierText + " " + quoteImapString(destination.identifier));
      connection->execute("UID STORE " + uniqueIdentifierText + " +FLAGS.SILENT (\\Deleted)");
      connection->execute("UID EXPUNGE " + uniqueIdentifierText);
    }

    if (const auto code = findUniqueIdentifierCode(result, "COPYUID")) {
      return ImapMessageReference{destination.identifier, code->first, code->second}.encode();
    }
    const auto found = findByMessageIdentifierHeader(destination.identifier, messageIdentifierHeader);
    if (!found) {
      throw std::runtime_error("Moved a message to \"" + destination.identifier + "\" but cannot find it there");
    }
    return ImapMessageReference{destination.identifier, selectedUniqueIdentifierValidity, *found}.encode();
  });
}

std::string ImapMailProvider::exportRawMessage(const std::string& messageIdentifier) {
  return withReconnect([&] {
    const auto reference = ImapMessageReference::decode(messageIdentifier);
    if (selectMailbox(reference.mailbox, true) != reference.uniqueIdentifierValidity) {
      throw std::runtime_error("Folder \"" + reference.mailbox + "\" was rebuilt on the server");
    }
    const auto fetched = fetchMessages(std::to_string(reference.uniqueIdentifier), "(UID BODY.PEEK[])");
    if (fetched.empty() || fetched.front().fullMessage.empty()) {
      throw std::runtime_error("Message no longer exists in \"" + reference.mailbox + "\"");
    }
    return fetched.front().fullMessage;
  });
}

std::string ImapMailProvider::importRawMessage(const MailFolder& destination, const std::string& rawMessage,
                                               bool isRead, std::chrono::sys_seconds receivedTime) {
  return withReconnect([&] {
    const std::string command = "APPEND " + quoteImapString(destination.identifier) + (isRead ? " (\\Seen)" : " ()") +
                                " " + quoteImapString(formatInternalDate(receivedTime));
    const auto result = connection->executeWithLiteral(command, rawMessage);
    if (const auto code = findUniqueIdentifierCode(result, "APPENDUID")) {
      return ImapMessageReference{destination.identifier, code->first, code->second}.encode();
    }
    const auto [headerSection, bodySection] = splitHeaderAndBody(rawMessage);
    const auto found =
      findByMessageIdentifierHeader(destination.identifier, parseEmail(headerSection, {}).messageIdentifier);
    if (!found) {
      throw std::runtime_error("Copied a message to \"" + destination.identifier + "\" but cannot find it there");
    }
    return ImapMessageReference{destination.identifier, selectedUniqueIdentifierValidity, *found}.encode();
  });
}

std::optional<EmailMessage> ImapMailProvider::findMessage(const std::string& messageIdentifier,
                                                          const std::string& folderIdentifier) {
  return withReconnect([&]() -> std::optional<EmailMessage> {
    const auto reference = ImapMessageReference::decode(messageIdentifier);
    if (reference.mailbox != folderIdentifier) {
      return std::nullopt;
    }
    const auto folder = findFolder(folderIdentifier);
    if (!folder || selectMailbox(reference.mailbox, true) != reference.uniqueIdentifierValidity) {
      return std::nullopt;
    }
    const auto fetched =
      fetchMessages(std::to_string(reference.uniqueIdentifier), "(UID FLAGS INTERNALDATE BODY.PEEK[HEADER])");
    if (fetched.empty()) {
      return std::nullopt;
    }
    return toEmailMessage(fetched.front(), *folder, reference.uniqueIdentifierValidity);
  });
}

std::optional<MailFolder> ImapMailProvider::findFolder(const std::string& folderIdentifier) {
  return withReconnect([&]() -> std::optional<MailFolder> {
    for (const auto& folder : folders()) {
      if (folder.identifier == folderIdentifier) {
        return folder;
      }
    }
    return std::nullopt;
  });
}

}  // namespace email_cleaner
