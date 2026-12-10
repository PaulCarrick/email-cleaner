#include "email_cleaner/authenticator.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>

#include <nlohmann/json.hpp>

namespace email_cleaner {

namespace {

constexpr const char* requestedScopes = "offline_access User.Read Mail.ReadWrite";

std::string authorityUrl(const Settings& settings, const std::string& endpoint) {
  return "https://login.microsoftonline.com/" + settings.tenant + "/oauth2/v2.0/" + endpoint;
}

}  // namespace

Authenticator::Authenticator(const HttpClient& httpClient, const Settings& settings, const AccountSettings& account)
  : httpClient(httpClient), settings(settings), account(account) {}

std::filesystem::path Authenticator::tokenCachePath() const {
  return settings.tokenCacheDirectory / (account.name + ".json");
}

std::string Authenticator::acquireAccessToken() {
  std::ifstream cacheStream(tokenCachePath());
  if (cacheStream) {
    try {
      const auto cache = nlohmann::json::parse(cacheStream);
      const auto refreshToken = cache.value("refresh_token", std::string());
      if (!refreshToken.empty()) {
        return refreshAccessToken(refreshToken);
      }
    } catch (const std::exception& error) {
      std::cerr << "Cached sign-in for \"" << account.name << "\" could not be used (" << error.what()
                << "); signing in again.\n";
    }
  }
  return signInWithDeviceCode();
}

std::string Authenticator::refreshAccessToken(const std::string& refreshToken) {
  const auto response = httpClient.postForm(authorityUrl(settings, "token"), {
    {"client_id", settings.applicationClientIdentifier},
    {"grant_type", "refresh_token"},
    {"refresh_token", refreshToken},
    {"scope", requestedScopes},
  });
  if (response.statusCode != 200) {
    throw std::runtime_error("refresh failed with HTTP " + std::to_string(response.statusCode));
  }
  return storeTokensFromResponse(response.body);
}

std::string Authenticator::signInWithDeviceCode() {
  const auto codeResponse = httpClient.postForm(authorityUrl(settings, "devicecode"), {
    {"client_id", settings.applicationClientIdentifier},
    {"scope", requestedScopes},
  });
  if (codeResponse.statusCode != 200) {
    throw std::runtime_error("Device code request failed (HTTP " + std::to_string(codeResponse.statusCode) +
                             "): " + codeResponse.body);
  }
  const auto codeDocument = nlohmann::json::parse(codeResponse.body);
  const auto deviceCode = codeDocument.at("device_code").get<std::string>();
  auto pollInterval = std::chrono::seconds(codeDocument.value("interval", 5));
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(codeDocument.value("expires_in", 900));

  std::cout << "\nSign in to account \"" << account.name << "\"";
  if (!account.emailAddress.empty()) {
    std::cout << " (" << account.emailAddress << ")";
  }
  std::cout << ":\n  " << codeDocument.value("message", std::string()) << "\n" << std::flush;

  while (std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(pollInterval);
    const auto tokenResponse = httpClient.postForm(authorityUrl(settings, "token"), {
      {"client_id", settings.applicationClientIdentifier},
      {"grant_type", "urn:ietf:params:oauth:grant-type:device_code"},
      {"device_code", deviceCode},
    });
    if (tokenResponse.statusCode == 200) {
      return storeTokensFromResponse(tokenResponse.body);
    }
    const auto errorDocument = nlohmann::json::parse(tokenResponse.body, nullptr, false);
    const auto errorCode = errorDocument.is_object() ? errorDocument.value("error", std::string()) : std::string();
    if (errorCode == "authorization_pending") {
      continue;
    }
    if (errorCode == "slow_down") {
      pollInterval += std::chrono::seconds(5);
      continue;
    }
    throw std::runtime_error("Sign-in failed for \"" + account.name + "\": " + tokenResponse.body);
  }
  throw std::runtime_error("Sign-in timed out for \"" + account.name + "\"");
}

std::string Authenticator::storeTokensFromResponse(const std::string& responseBody) {
  const auto tokenDocument = nlohmann::json::parse(responseBody);
  const auto accessToken = tokenDocument.at("access_token").get<std::string>();
  const auto refreshToken = tokenDocument.value("refresh_token", std::string());
  if (!refreshToken.empty()) {
    std::filesystem::create_directories(settings.tokenCacheDirectory);
    std::filesystem::permissions(settings.tokenCacheDirectory, std::filesystem::perms::owner_all,
                                 std::filesystem::perm_options::replace);
    const auto cachePath = tokenCachePath();
    {
      std::ofstream cacheStream(cachePath, std::ios::trunc);
      cacheStream << nlohmann::json{{"refresh_token", refreshToken}}.dump();
    }
    std::filesystem::permissions(cachePath, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace);
  }
  return accessToken;
}

}  // namespace email_cleaner
