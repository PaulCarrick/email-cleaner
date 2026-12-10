#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "email_cleaner/email_message.hpp"
#include "email_cleaner/http_client.hpp"

namespace email_cleaner {

struct MailFolder {
  std::string identifier;
  // Full path such as "Inbox/Receipts".
  std::string displayPath;
  // Name of the top-level folder this folder lives under, used for exclusions.
  std::string topLevelName;
};

// Minimal Microsoft Graph mail client for one signed-in account.
class GraphClient {
public:
  // The token provider is called once at construction and again whenever Graph answers
  // HTTP 401, so long scans keep working after the access token expires.
  GraphClient(const HttpClient& httpClient, std::function<std::string()> accessTokenProvider, std::string accountName);

  // Returns the signed-in user's primary address (mail, or userPrincipalName when mail is empty).
  std::string fetchSignedInAddress() const;
  std::vector<MailFolder> listMailFolders() const;
  std::vector<EmailMessage> listMessages(const MailFolder& folder) const;
  MailFolder findOrCreateTopLevelFolder(const std::string& displayName) const;
  void moveMessage(const std::string& messageIdentifier, const std::string& destinationFolderIdentifier) const;

private:
  // Sends a request, retrying when Graph throttles (HTTP 429) or is briefly unavailable (503, 504),
  // and refreshing the access token once when it has expired (HTTP 401).
  nlohmann::json sendRequest(const std::string& method, const std::string& url, const std::string& jsonBody) const;
  void collectChildFolders(const std::string& parentIdentifier, const std::string& parentPath,
                           const std::string& topLevelName, std::vector<MailFolder>& folders) const;
  std::map<std::string, std::string> requestHeaders() const;

  const HttpClient& httpClient;
  std::function<std::string()> accessTokenProvider;
  mutable std::string accessToken;
  std::string accountName;
};

}  // namespace email_cleaner
