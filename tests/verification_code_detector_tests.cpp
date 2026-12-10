#include <gtest/gtest.h>

#include "email_cleaner/verification_code_detector.hpp"
#include "test_helpers.hpp"

using email_cleaner::VerificationCodeDetector;

TEST(VerificationCodeDetectorTests, MatchesPhraseInSubjectOrBodyIgnoringCase) {
  const VerificationCodeDetector detector({"verification code", "One-Time  Passcode"}, std::chrono::days(7), nullptr);
  EXPECT_TRUE(detector.containsVerificationPhrase(
    makeMessage("a", "master", "2026-01-01T00:00:00Z", "Your Verification Code", "123456")));
  EXPECT_TRUE(detector.containsVerificationPhrase(
    makeMessage("b", "master", "2026-01-01T00:00:00Z", "Sign in", "Your one-time\npasscode is 123456")));
  EXPECT_FALSE(detector.containsVerificationPhrase(
    makeMessage("c", "master", "2026-01-01T00:00:00Z", "Newsletter", "Nothing to see")));
}

TEST(VerificationCodeDetectorTests, OnlyReportsCodesOlderThanMaximumAge) {
  const VerificationCodeDetector detector({"verification code"}, std::chrono::days(7), nullptr);
  const auto currentTime = email_cleaner::parseIsoTimestamp("2026-01-20T00:00:00Z");
  const auto actions = detector.findOldVerificationCodes(
    {
      makeMessage("old", "master", "2026-01-10T00:00:00Z", "Verification code", "1"),
      makeMessage("recent", "master", "2026-01-15T00:00:00Z", "Verification code", "2"),
      makeMessage("unrelated", "master", "2026-01-01T00:00:00Z", "Invoice", "3"),
    },
    currentTime);
  ASSERT_EQ(actions.size(), 1u);
  EXPECT_EQ(actions.front().message.identifier, "old");
  EXPECT_EQ(actions.front().reason, email_cleaner::CleanupReason::OldVerificationCode);
}

TEST(VerificationCodeDetectorTests, JudgeMustAgreeAndIsOnlyAskedAboutOldPhraseMatches) {
  FakeContentJudge judge;
  judge.verificationAnswer = false;
  const VerificationCodeDetector detector({"verification code"}, std::chrono::days(7), &judge);
  const auto currentTime = email_cleaner::parseIsoTimestamp("2026-01-20T00:00:00Z");
  const auto actions = detector.findOldVerificationCodes(
    {
      makeMessage("old", "master", "2026-01-10T00:00:00Z", "Verification code", "1"),
      makeMessage("recent", "master", "2026-01-19T00:00:00Z", "Verification code", "2"),
      makeMessage("unrelated", "master", "2026-01-01T00:00:00Z", "Invoice", "3"),
    },
    currentTime);
  EXPECT_TRUE(actions.empty());
  EXPECT_EQ(judge.verificationRequests, 1);
}
