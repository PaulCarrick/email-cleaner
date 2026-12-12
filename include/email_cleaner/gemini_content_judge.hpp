#pragma once

#include <functional>
#include <string>

#include <nlohmann/json_fwd.hpp>

#include "email_cleaner/content_judge.hpp"
#include "email_cleaner/http_client.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// Asks Google Gemini to judge email contents. Reads the API key from the environment variable
// named in the settings, so the key never has to be written into the settings file.
class GeminiContentJudge : public ContentJudge {
public:
  using KeySource = std::function<std::string()>;

  // keychainKeySource is asked for the key when the environment variable is not set; by default
  // it reads the secrets file.
  GeminiContentJudge(const HttpClient& httpClient, const GeminiSettings& settings, KeySource keychainKeySource = {});

  std::vector<int> scoreSimilarity(const std::vector<EmailMessage>& messages,
                                   const std::vector<std::pair<std::size_t, std::size_t>>& pairs) override;
  bool isVerificationCode(const EmailMessage& message) override;

  // Builds the text describing one message that is sent to Gemini; exposed for tests.
  static std::string describeMessage(const EmailMessage& message, std::size_t maximumCharacters);

  // Pulls the JSON answer out of a generateContent response; exposed for tests.
  static nlohmann::json extractAnswer(const std::string& responseBody);

private:
  nlohmann::json generate(const std::string& prompt, const nlohmann::json& responseSchema) const;

  const HttpClient& httpClient;
  const GeminiSettings& settings;
  std::string apiKey;
};

}  // namespace email_cleaner
