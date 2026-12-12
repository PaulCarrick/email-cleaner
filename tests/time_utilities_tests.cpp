#include <stdexcept>

#include <gtest/gtest.h>

#include "email_cleaner/time_utilities.hpp"

TEST(TimeUtilitiesTests, ParsesAndFormatsRoundTrip) {
  const auto timestamp = email_cleaner::parseIsoTimestamp("2026-12-10T20:15:23Z");
  EXPECT_EQ(email_cleaner::formatIsoTimestamp(timestamp), "2026-12-10T20:15:23Z");
}

TEST(TimeUtilitiesTests, AcceptsFractionalSeconds) {
  EXPECT_EQ(email_cleaner::parseIsoTimestamp("2026-12-10T20:15:23.1234567Z"),
            email_cleaner::parseIsoTimestamp("2026-12-10T20:15:23Z"));
}

TEST(TimeUtilitiesTests, RejectsInvalidTimestamps) {
  EXPECT_THROW(email_cleaner::parseIsoTimestamp("not a time"), std::runtime_error);
  EXPECT_THROW(email_cleaner::parseIsoTimestamp("2026-02-30T00:00:00Z"), std::runtime_error);
  EXPECT_THROW(email_cleaner::parseIsoTimestamp("2026-12-10T20:15:23+02:00"), std::runtime_error);
}
