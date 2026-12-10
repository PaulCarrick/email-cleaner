#include "email_cleaner/graph_client.hpp"

#include <chrono>
#include <stdexcept>
#include <thread>
#include <utility>

#include <nlohmann/json.hpp>

#include "email_cleaner/time_utilities.hpp"

namespace email_cleaner {

namespace {

constexpr const char* graphBaseUrl = "https://graph.microsoft.com/v1.0";
constexpr int maximumAttempts = 6;

std::string stringOrEmpty(const nlohmann::json& document, const char* key) {
  const auto iterator = document.find(key);
  return iterator != document.end() && iterator->is_string() ? iterator->get<std::string>() : std::string();
}

}  // namespace

GraphClient::GraphClient(const HttpClient& httpClient, std::function<std::string()> accessTokenProvider,
                         std::string accountName)
  : httpClient(httpClient),
    accessTokenProvider(std::move(accessTokenProvider)),
    accountName(std::move(accountName)) {
  accessToken = this->accessTokenProvider();
}

std::map<std::string, std::string> GraphClient::requestHeaders() const {
  return {
    {"Authorization", "Bearer " + accessToken},
    {"Accept", "application/json"},
    {"Prefer", "outlook.body-content-type=\"text\""},
  };
}

nlohmann::json GraphClient::sendRequest(
  const std::string& method,
  const std::string& url,
  const std::string& jsonBody) const {
  bool refreshedToken = false;
  for (int attempt = 1; attempt <= maximumAttempts; ++attempt) {
    const auto response = method == "POST" ? httpClient.postJson(url, jsonBody, requestHeaders())
                                           : httpClient.get(url, requestHeaders());
    if (response.statusCode >= 200 && response.statusCode < 300) {
      return response.body.empty() ? nlohmann::json::object() : nlohmann::json::parse(response.body);
    }
    if (response.statusCode == 401 && !refreshedToken) {
      accessToken = accessTokenProvider();
      refreshedToken = true;
      continue;
    }
    const bool retryable = response.statusCode == 429 || response.statusCode == 503 || response.statusCode == 504;
    if (!retryable || attempt == maximumAttempts) {
      throw std::runtime_error("Graph " + method + " " + url + " failed for \"" + accountName + "\" (HTTP " +
                               std::to_string(response.statusCode) + "): " + response.body);
    }
    int waitSeconds = 1 << attempt;
    const auto retryAfter = response.headers.find("retry-after");
    if (retryAfter != response.headers.end()) {
      try {
        waitSeconds = std::max(1, std::stoi(retryAfter->second));
      } catch (const std::exception&) {
        // Keep the exponential backoff value.
      }
    }
    std::this_thread::sleep_for(std::chrono::seconds(waitSeconds));
  }
  throw std::logic_error("unreachable");
}

std::string GraphClient::fetchSignedInAddress() const {
  const auto document = sendRequest("GET", std::string(graphBaseUrl) + "/me?$select=mail,userPrincipalName", {});
  const auto mail = stringOrEmpty(document, "mail");
  return mail.empty() ? stringOrEmpty(document, "userPrincipalName") : mail;
}

void GraphClient::collectChildFolders(const std::string& parentIdentifier, const std::string& parentPath,
                                      const std::string& topLevelName, std::vector<MailFolder>& folders) const {
  std::string url = std::string(graphBaseUrl) + "/me/mailFolders/" + HttpClient::urlEncode(parentIdentifier) +
                    "/childFolders?$top=100&$select=id,displayName,childFolderCount";
  while (!url.empty()) {
    const auto page = sendRequest("GET", url, {});
    for (const auto& folderDocument : page.at("value")) {
      MailFolder folder{
        folderDocument.at("id").get<std::string>(),
        parentPath + "/" + stringOrEmpty(folderDocument, "displayName"),
        topLevelName,
      };
      folders.push_back(folder);
      if (folderDocument.value("childFolderCount", 0) > 0) {
        collectChildFolders(folder.identifier, folder.displayPath, topLevelName, folders);
      }
    }
    url = stringOrEmpty(page, "@odata.nextLink");
  }
}

std::vector<MailFolder> GraphClient::listMailFolders() const {
  std::vector<MailFolder> folders;
  std::string url = std::string(graphBaseUrl) + "/me/mailFolders?$top=100&$select=id,displayName,childFolderCount";
  while (!url.empty()) {
    const auto page = sendRequest("GET", url, {});
    for (const auto& folderDocument : page.at("value")) {
      const auto displayName = stringOrEmpty(folderDocument, "displayName");
      MailFolder folder{folderDocument.at("id").get<std::string>(), displayName, displayName};
      folders.push_back(folder);
      if (folderDocument.value("childFolderCount", 0) > 0) {
        collectChildFolders(folder.identifier, folder.displayPath, displayName, folders);
      }
    }
    url = stringOrEmpty(page, "@odata.nextLink");
  }
  return folders;
}

std::vector<EmailMessage> GraphClient::listMessages(const MailFolder& folder) const {
  std::vector<EmailMessage> messages;
  std::string url = std::string(graphBaseUrl) + "/me/mailFolders/" + HttpClient::urlEncode(folder.identifier) +
                    "/messages?$top=100&$select=id,internetMessageId,subject,from,receivedDateTime,body";
  while (!url.empty()) {
    const auto page = sendRequest("GET", url, {});
    for (const auto& messageDocument : page.at("value")) {
      EmailMessage message;
      message.identifier = messageDocument.at("id").get<std::string>();
      message.accountName = accountName;
      message.folderName = folder.displayPath;
      message.internetMessageIdentifier = stringOrEmpty(messageDocument, "internetMessageId");
      message.subject = stringOrEmpty(messageDocument, "subject");
      const auto fromIterator = messageDocument.find("from");
      if (fromIterator != messageDocument.end() && fromIterator->is_object()) {
        message.senderAddress = stringOrEmpty(fromIterator->value("emailAddress", nlohmann::json::object()), "address");
      }
      const auto bodyIterator = messageDocument.find("body");
      if (bodyIterator != messageDocument.end() && bodyIterator->is_object()) {
        message.bodyText = stringOrEmpty(*bodyIterator, "content");
      }
      const auto receivedText = stringOrEmpty(messageDocument, "receivedDateTime");
      if (!receivedText.empty()) {
        message.receivedTime = parseIsoTimestamp(receivedText);
      }
      messages.push_back(std::move(message));
    }
    url = stringOrEmpty(page, "@odata.nextLink");
  }
  return messages;
}

MailFolder GraphClient::findOrCreateTopLevelFolder(const std::string& displayName) const {
  std::string url = std::string(graphBaseUrl) + "/me/mailFolders?$top=100&$select=id,displayName";
  while (!url.empty()) {
    const auto page = sendRequest("GET", url, {});
    for (const auto& folderDocument : page.at("value")) {
      if (stringOrEmpty(folderDocument, "displayName") == displayName) {
        return MailFolder{folderDocument.at("id").get<std::string>(), displayName, displayName};
      }
    }
    url = stringOrEmpty(page, "@odata.nextLink");
  }
  const auto created = sendRequest(
    "POST", std::string(graphBaseUrl) + "/me/mailFolders", nlohmann::json{{"displayName", displayName}}.dump());
  return MailFolder{created.at("id").get<std::string>(), displayName, displayName};
}

void GraphClient::moveMessage(const std::string& messageIdentifier,
                              const std::string& destinationFolderIdentifier) const {
  sendRequest("POST",
              std::string(graphBaseUrl) + "/me/messages/" + HttpClient::urlEncode(messageIdentifier) + "/move",
              nlohmann::json{{"destinationId", destinationFolderIdentifier}}.dump());
}

}  // namespace email_cleaner
