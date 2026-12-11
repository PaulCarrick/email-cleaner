#include <filesystem>

#include <gtest/gtest.h>

#include "email_cleaner/date_windows.hpp"
#include "email_cleaner/time_utilities.hpp"

using email_cleaner::WindowSize;

namespace {

// Midday avoids time zone edge cases: the windows are in local time.
const auto thursdayNoon = email_cleaner::parseIsoTimestamp("2026-12-10T12:00:00Z");

}  // namespace

TEST(DateWindowsTests, WeeksRunMondayToSundayAndStepBack) {
  const auto week = email_cleaner::windowContaining(thursdayNoon, WindowSize::Week);
  EXPECT_TRUE(week.contains(thursdayNoon));
  EXPECT_EQ(std::chrono::duration_cast<std::chrono::hours>(week.end - week.start).count() / 24, 7);
  EXPECT_EQ(email_cleaner::formatImapSearchDate(week.start), "7-Dec-2026");
  const auto previous = email_cleaner::windowBefore(week, WindowSize::Week);
  EXPECT_EQ(previous.end, week.start);
  EXPECT_EQ(email_cleaner::formatImapSearchDate(previous.start), "30-Nov-2026");
}

TEST(DateWindowsTests, DaysAndMonths) {
  const auto day = email_cleaner::windowContaining(thursdayNoon, WindowSize::Day);
  EXPECT_EQ(email_cleaner::formatImapSearchDate(day.start), "10-Dec-2026");
  EXPECT_EQ(email_cleaner::formatImapSearchDate(day.end), "11-Dec-2026");
  const auto month = email_cleaner::windowContaining(thursdayNoon, WindowSize::Month);
  EXPECT_EQ(email_cleaner::formatImapSearchDate(month.start), "1-Dec-2026");
  EXPECT_EQ(email_cleaner::formatImapSearchDate(month.end), "1-Jan-2027");
  EXPECT_EQ(email_cleaner::formatImapSearchDate(email_cleaner::windowBefore(month, WindowSize::Month).start), "1-Nov-2026");
}

TEST(DateWindowsTests, ProcessedRangesMergeAndPersist) {
  const auto path = std::filesystem::temp_directory_path() / "email-cleaner-test-ranges.json";
  std::filesystem::remove(path);
  const auto week = email_cleaner::windowContaining(thursdayNoon, WindowSize::Week);
  const auto previous = email_cleaner::windowBefore(week, WindowSize::Week);
  {
    email_cleaner::ProcessedRanges ranges(path);
    ranges.add(previous);
    ranges.add(week);
    EXPECT_EQ(ranges.ranges().size(), 1u);
  }
  email_cleaner::ProcessedRanges reloaded(path);
  EXPECT_TRUE(reloaded.covers(previous));
  EXPECT_TRUE(reloaded.covers(email_cleaner::windowContaining(thursdayNoon, WindowSize::Day)));
  EXPECT_FALSE(reloaded.covers(email_cleaner::windowBefore(previous, WindowSize::Week)));
  reloaded.clear();
  EXPECT_FALSE(email_cleaner::ProcessedRanges(path).covers(previous));
  std::filesystem::remove(path);
}
