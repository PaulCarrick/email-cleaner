#include "email_cleaner/date_windows.hpp"

#include <algorithm>
#include <array>
#include <ctime>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "email_cleaner/platform.hpp"
#include "email_cleaner/time_utilities.hpp"

namespace email_cleaner {

namespace {

std::tm toLocal(std::chrono::sys_seconds time) {
  const std::time_t seconds = static_cast<std::time_t>(time.time_since_epoch().count());
  return toLocalTime(seconds);
}

std::chrono::sys_seconds fromLocal(std::tm local) {
  local.tm_isdst = -1;  // Let the system decide daylight saving time for that date.
  return std::chrono::sys_seconds{std::chrono::seconds{std::mktime(&local)}};
}

}  // namespace

WindowSize parseWindowSize(const std::string& text) {
  if (text == "day") return WindowSize::Day;
  if (text == "week") return WindowSize::Week;
  if (text == "month") return WindowSize::Month;
  throw std::runtime_error("Invalid settings: batchWindow must be day, week or month, not \"" + text + "\"");
}

std::string describeWindowSize(WindowSize size) {
  switch (size) {
    case WindowSize::Day: return "day";
    case WindowSize::Week: return "week";
    case WindowSize::Month: return "month";
  }
  return "week";
}

DateWindow windowContaining(std::chrono::sys_seconds time, WindowSize size) {
  std::tm local = toLocal(time);
  local.tm_hour = 0;
  local.tm_min = 0;
  local.tm_sec = 0;
  if (size == WindowSize::Week) {
    local.tm_mday -= (local.tm_wday + 6) % 7;  // Back to Monday.
  } else if (size == WindowSize::Month) {
    local.tm_mday = 1;
  }
  std::tm endLocal = local;
  if (size == WindowSize::Day) {
    endLocal.tm_mday += 1;
  } else if (size == WindowSize::Week) {
    endLocal.tm_mday += 7;
  } else {
    endLocal.tm_mon += 1;
  }
  return {fromLocal(local), fromLocal(endLocal)};
}

DateWindow windowBefore(const DateWindow& window, WindowSize size) {
  return windowContaining(window.start - std::chrono::seconds(1), size);
}

std::string formatImapSearchDate(std::chrono::sys_seconds time) {
  static constexpr std::array<const char*, 12> monthNames = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                                             "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  const std::tm local = toLocal(time);
  return std::to_string(local.tm_mday) + "-" + monthNames[static_cast<std::size_t>(local.tm_mon)] + "-" +
         std::to_string(local.tm_year + 1900);
}

ProcessedRanges::ProcessedRanges(std::filesystem::path filePath) : filePath(std::move(filePath)) {
  std::ifstream stream(this->filePath);
  if (!stream) {
    return;
  }
  const auto document = nlohmann::json::parse(stream, nullptr, false);
  if (!document.is_object()) {
    return;
  }
  for (const auto& range : document.value("ranges", nlohmann::json::array())) {
    mergedRanges.push_back({parseIsoTimestamp(range.at("start").get<std::string>()),
                            parseIsoTimestamp(range.at("end").get<std::string>())});
  }
}

bool ProcessedRanges::covers(const DateWindow& window) const {
  for (const auto& range : mergedRanges) {
    if (range.start <= window.start && window.end <= range.end) {
      return true;
    }
  }
  return false;
}

void ProcessedRanges::add(const DateWindow& window) {
  mergedRanges.push_back(window);
  std::sort(mergedRanges.begin(), mergedRanges.end(),
            [](const DateWindow& first, const DateWindow& second) { return first.start < second.start; });
  std::vector<DateWindow> merged;
  for (const auto& range : mergedRanges) {
    if (!merged.empty() && range.start <= merged.back().end) {
      merged.back().end = std::max(merged.back().end, range.end);
    } else {
      merged.push_back(range);
    }
  }
  mergedRanges = std::move(merged);
  save();
}

void ProcessedRanges::clear() {
  mergedRanges.clear();
  save();
}

void ProcessedRanges::save() const {
  nlohmann::json document = {{"ranges", nlohmann::json::array()}};
  for (const auto& range : mergedRanges) {
    document["ranges"].push_back({{"start", formatIsoTimestamp(range.start)}, {"end", formatIsoTimestamp(range.end)}});
  }
  if (filePath.has_parent_path()) {
    std::filesystem::create_directories(filePath.parent_path());
  }
  const auto temporaryPath = filePath.string() + ".saving";
  {
    std::ofstream stream(temporaryPath, std::ios::trunc);
    stream << document.dump(2);
  }
  std::filesystem::rename(temporaryPath, filePath);
}

}  // namespace email_cleaner
