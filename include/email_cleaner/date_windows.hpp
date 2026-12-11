#pragma once

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

namespace email_cleaner {

enum class WindowSize { Day, Week, Month };

WindowSize parseWindowSize(const std::string& text);
std::string describeWindowSize(WindowSize size);

// A calendar period in local time, from start (inclusive) to end (exclusive). Weeks run from
// Monday to Sunday, so windows do not shift between runs.
struct DateWindow {
  std::chrono::sys_seconds start{};
  std::chrono::sys_seconds end{};

  bool contains(std::chrono::sys_seconds time) const { return start <= time && time < end; }
};

DateWindow windowContaining(std::chrono::sys_seconds time, WindowSize size);
DateWindow windowBefore(const DateWindow& window, WindowSize size);

// The date of a time in local time, in IMAP's search form, such as "7-Dec-2026".
std::string formatImapSearchDate(std::chrono::sys_seconds time);

// The periods whose mail has been cleaned, kept in a file so later runs can skip them.
class ProcessedRanges {
public:
  explicit ProcessedRanges(std::filesystem::path filePath);

  bool covers(const DateWindow& window) const;
  void add(const DateWindow& window);
  void clear();
  const std::vector<DateWindow>& ranges() const { return mergedRanges; }

private:
  void save() const;

  std::filesystem::path filePath;
  std::vector<DateWindow> mergedRanges;
};

}  // namespace email_cleaner
