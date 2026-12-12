#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "email_cleaner/gemini_content_judge.hpp"
#include "test_helpers.hpp"

TEST(GeminiContentJudgeTests, ExtractsJsonAnswerFromResponse) {
  const std::string response = R"({"candidates":[{"content":{"parts":[{"text":"{\"groups\": [[0, 2]]}"}]}}]})";
  const auto answer = email_cleaner::GeminiContentJudge::extractAnswer(response);
  EXPECT_EQ(answer.at("groups").at(0).at(1).get<int>(), 2);
}

TEST(GeminiContentJudgeTests, DescribeMessageTruncatesBodyWithoutSplittingCharacters) {
  auto message = makeMessage("a", "master", "2026-01-01T00:00:00Z", "Subject", "aé" + std::string(100, 'x'));
  const auto description = email_cleaner::GeminiContentJudge::describeMessage(message, 2);
  EXPECT_NE(description.find("Subject: Subject"), std::string::npos);
  EXPECT_NE(description.find("Body:\na [truncated]"), std::string::npos);
}

TEST(GeminiContentJudgeTests, RequiresApiKey) {
  email_cleaner::HttpClient httpClient;
  email_cleaner::GeminiSettings settings;
  settings.apiKeyEnvironmentVariable = "EMAIL_CLEANER_TEST_KEY_THAT_IS_NOT_SET";
  EXPECT_THROW(email_cleaner::GeminiContentJudge(httpClient, settings, [] { return std::string(); }),
               std::runtime_error);
}
