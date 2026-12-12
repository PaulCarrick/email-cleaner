#include "email_cleaner/time_utilities.hpp"

#include <cstdio>
#include <stdexcept>

namespace email_cleaner {

std::chrono::sys_seconds parseIsoTimestamp(const std::string& timestampText) {
  int year = 0;
  unsigned month = 0;
  unsigned day = 0;
  int hour = 0;
  int minute = 0;
  int second = 0;
  int charactersConsumed = 0;
  const int fieldsRead = std::sscanf(
    timestampText.c_str(), "%4d-%2u-%2uT%2d:%2d:%2d%n",
    &year, &month, &day, &hour, &minute, &second, &charactersConsumed);
  if (fieldsRead != 6) {
    throw std::runtime_error("Invalid timestamp: " + timestampText);
  }

  const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{month}, std::chrono::day{day}};
  if (!date.ok() || hour > 23 || minute > 59 || second > 60 || hour < 0 || minute < 0 || second < 0) {
    throw std::runtime_error("Invalid timestamp: " + timestampText);
  }

  // Accept optional fractional seconds followed by "Z" or nothing; Graph returns UTC.
  std::size_t position = static_cast<std::size_t>(charactersConsumed);
  if (position < timestampText.size() && timestampText[position] == '.') {
    ++position;
    while (position < timestampText.size() && timestampText[position] >= '0' && timestampText[position] <= '9') {
      ++position;
    }
  }
  if (position < timestampText.size() && timestampText[position] == 'Z') {
    ++position;
  }
  if (position != timestampText.size()) {
    throw std::runtime_error("Unsupported timestamp (expected UTC): " + timestampText);
  }

  return std::chrono::sys_days{date} + std::chrono::hours{hour} + std::chrono::minutes{minute} +
         std::chrono::seconds{second};
}

std::string formatIsoTimestamp(std::chrono::sys_seconds timestamp) {
  const auto dayPoint = std::chrono::floor<std::chrono::days>(timestamp);
  const std::chrono::year_month_day date{dayPoint};
  const std::chrono::hh_mm_ss timeOfDay{timestamp - dayPoint};
  char buffer[32];
  std::snprintf(
    buffer, sizeof(buffer), "%04d-%02u-%02uT%02d:%02d:%02dZ",
    static_cast<int>(date.year()), static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()),
    static_cast<int>(timeOfDay.hours().count()), static_cast<int>(timeOfDay.minutes().count()),
    static_cast<int>(timeOfDay.seconds().count()));
  return buffer;
}

}  // namespace email_cleaner
