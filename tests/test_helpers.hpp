#pragma once

#include <deque>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "email_cleaner/content_judge.hpp"
#include "email_cleaner/email_message.hpp"
#include "email_cleaner/line_transport.hpp"
#include "email_cleaner/mail_provider.hpp"
#include "email_cleaner/time_utilities.hpp"

inline email_cleaner::EmailMessage makeMessage(const std::string& identifier, const std::string& accountName,
                                               const std::string& receivedTimestamp,
                                               const std::string& subject = "Weekly update",
                                               const std::string& bodyText = "Hello there",
                                               const std::string& senderAddress = "news@example.com") {
  email_cleaner::EmailMessage message;
  message.identifier = identifier;
  message.accountName = accountName;
  message.folderIdentifier = "INBOX";
  message.folderPath = "INBOX";
  message.senderAddress = senderAddress;
  message.subject = subject;
  message.bodyText = bodyText;
  message.receivedTime = email_cleaner::parseIsoTimestamp(receivedTimestamp);
  return message;
}

// Judge with scripted answers, recording what it was asked.
class FakeContentJudge : public email_cleaner::ContentJudge {
public:
  int scoreToReturn = 0;
  bool verificationAnswer = true;
  std::vector<std::vector<email_cleaner::EmailMessage>> scoreRequests;
  int verificationRequests = 0;

  std::vector<int> scoreSimilarity(const std::vector<email_cleaner::EmailMessage>& messages,
                                   const std::vector<std::pair<std::size_t, std::size_t>>& pairs) override {
    scoreRequests.push_back(messages);
    return std::vector<int>(pairs.size(), scoreToReturn);
  }

  bool isVerificationCode(const email_cleaner::EmailMessage&) override {
    ++verificationRequests;
    return verificationAnswer;
  }
};

// Plays back a server script: every line the client writes must match the next expected line.
class ScriptedTransport : public email_cleaner::LineTransport {
public:
  struct Step {
    std::string expectedWrite;  // empty: server output sent when the connection opens (the greeting)
    std::string serverOutput;   // raw bytes, lines ending in CRLF
  };

  explicit ScriptedTransport(std::deque<Step>* steps) : steps(steps) {}

  void open(const std::string&, int) override {
    opened = true;
    feedReadySteps();
  }
  void close() override { opened = false; }
  bool isOpen() const override { return opened; }

  void write(std::string_view data) override {
    pendingWrite += data;
    std::size_t lineEnd;
    while ((lineEnd = pendingWrite.find("\r\n")) != std::string::npos) {
      const std::string line = pendingWrite.substr(0, lineEnd);
      pendingWrite.erase(0, lineEnd + 2);
      if (steps->empty()) {
        throw std::runtime_error("Unexpected client write: " + line);
      }
      if (steps->front().expectedWrite != line) {
        throw std::runtime_error("Expected client write \"" + steps->front().expectedWrite + "\" but got \"" + line +
                                 "\"");
      }
      buffer += steps->front().serverOutput;
      steps->pop_front();
    }
  }

  std::string readLine() override {
    const auto lineEnd = buffer.find("\r\n");
    if (lineEnd == std::string::npos) {
      throw email_cleaner::ConnectionLostError("Script has no more server output");
    }
    std::string line = buffer.substr(0, lineEnd);
    buffer.erase(0, lineEnd + 2);
    return line;
  }

  std::string readExactly(std::size_t count) override {
    if (buffer.size() < count) {
      throw email_cleaner::ConnectionLostError("Script has too little server output");
    }
    std::string data = buffer.substr(0, count);
    buffer.erase(0, count);
    return data;
  }

private:
  void feedReadySteps() {
    while (!steps->empty() && steps->front().expectedWrite.empty()) {
      buffer += steps->front().serverOutput;
      steps->pop_front();
    }
  }

  std::deque<Step>* steps;
  std::string buffer;
  std::string pendingWrite;
  bool opened = false;
};

// In-memory mailbox for testing code that moves messages.
class FakeMailProvider : public email_cleaner::MailProvider {
public:
  explicit FakeMailProvider(std::string name) : name(std::move(name)) {
    folderList = {{"INBOX", "INBOX", "INBOX", ""}, {"Deleted Items", "Deleted Items", "Deleted Items", "\\Trash"}};
  }

  struct StoredMessage {
    std::string folderIdentifier;
    std::string rawMessage;
    bool isRead = false;
  };

  std::string name;
  std::vector<email_cleaner::MailFolder> folderList;
  std::map<std::string, StoredMessage> messages;
  int nextIdentifier = 1;
  bool failMoves = false;

  std::string addMessage(const std::string& folderIdentifier, const std::string& rawMessage) {
    const std::string identifier = name + "-" + std::to_string(nextIdentifier++);
    messages[identifier] = {folderIdentifier, rawMessage, false};
    return identifier;
  }

  const std::string& accountName() const override { return name; }
  std::string connect() override { return name + "@example.com"; }
  std::vector<email_cleaner::MailFolder> listFolders() override { return folderList; }
  std::vector<email_cleaner::EmailMessage> listMessages(const email_cleaner::MailFolder&) override { return {}; }
  // Messages that scans can find, kept until they are moved out of their folder.
  std::vector<email_cleaner::EmailMessage> scannable;
  std::size_t scanCount = 0;  // Calls to listMessagesBetween.

  std::string addScannable(const std::string& folderIdentifier, email_cleaner::EmailMessage message) {
    message.identifier = addMessage(folderIdentifier, "raw " + message.subject);
    message.accountName = name;
    message.folderIdentifier = folderIdentifier;
    message.folderPath = folderIdentifier;
    scannable.push_back(message);
    return message.identifier;
  }

  std::vector<email_cleaner::EmailMessage> listMessagesBetween(const email_cleaner::MailFolder& folder,
                                                               std::chrono::sys_seconds start,
                                                               std::chrono::sys_seconds end) override {
    ++scanCount;
    std::vector<email_cleaner::EmailMessage> found;
    for (const auto& message : scannable) {
      const auto stored = messages.find(message.identifier);
      if (stored != messages.end() && stored->second.folderIdentifier == folder.identifier &&
          start <= message.receivedTime && message.receivedTime < end) {
        found.push_back(message);
      }
    }
    for (std::size_t index = 0; index < found.size(); ++index) {
      reportProgress(found[index], index + 1, found.size());
    }
    return found;
  }

  std::optional<std::chrono::sys_seconds> oldestMessageTime(const email_cleaner::MailFolder& folder) override {
    std::optional<std::chrono::sys_seconds> oldest;
    for (const auto& message : scannable) {
      if (message.folderIdentifier == folder.identifier && (!oldest || message.receivedTime < *oldest)) {
        oldest = message.receivedTime;
      }
    }
    return oldest;
  }

  email_cleaner::MailFolder ensureTopLevelFolder(const std::string& displayName) override {
    for (const auto& folder : folderList) {
      if (folder.identifier == displayName) return folder;
    }
    folderList.push_back({displayName, displayName, displayName, ""});
    return folderList.back();
  }

  email_cleaner::MailFolder deletedItemsFolder() override { return folderList[1]; }
  email_cleaner::MailFolder archiveFolder() override { return ensureTopLevelFolder("Archive"); }
  email_cleaner::MailFolder junkFolder() override { return ensureTopLevelFolder("Junk"); }

  std::string moveMessage(const std::string& messageIdentifier,
                          const email_cleaner::MailFolder& destination) override {
    if (failMoves) throw std::runtime_error("move failed");
    auto stored = messages.at(messageIdentifier);
    messages.erase(messageIdentifier);
    const std::string newIdentifier = name + "-" + std::to_string(nextIdentifier++);
    stored.folderIdentifier = destination.identifier;
    messages[newIdentifier] = stored;
    return newIdentifier;
  }

  std::string exportRawMessage(const std::string& messageIdentifier) override {
    return messages.at(messageIdentifier).rawMessage;
  }

  std::string importRawMessage(const email_cleaner::MailFolder& destination, const std::string& rawMessage,
                               bool isRead, std::chrono::sys_seconds) override {
    const std::string identifier = addMessage(destination.identifier, rawMessage);
    messages[identifier].isRead = isRead;
    return identifier;
  }

  std::optional<email_cleaner::EmailMessage> findMessage(const std::string& messageIdentifier,
                                                         const std::string& folderIdentifier) override {
    const auto iterator = messages.find(messageIdentifier);
    if (iterator == messages.end() || iterator->second.folderIdentifier != folderIdentifier) return std::nullopt;
    email_cleaner::EmailMessage message;
    message.identifier = messageIdentifier;
    return message;
  }

  std::optional<email_cleaner::MailFolder> findFolder(const std::string& folderIdentifier) override {
    for (const auto& folder : folderList) {
      if (folder.identifier == folderIdentifier) return folder;
    }
    return std::nullopt;
  }

  std::size_t countIn(const std::string& folderIdentifier) const {
    std::size_t count = 0;
    for (const auto& [identifier, stored] : messages) {
      if (stored.folderIdentifier == folderIdentifier) ++count;
    }
    return count;
  }
};
