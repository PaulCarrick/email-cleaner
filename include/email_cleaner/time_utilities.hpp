#pragma once

#include <chrono>
#include <string>

namespace email_cleaner {

// Parses an ISO 8601 UTC timestamp such as "2026-12-10T20:15:23Z" (fractional seconds allowed).
// Throws std::runtime_error when the text is not a valid timestamp.
std::chrono::sys_seconds parseIsoTimestamp(const std::string& timestampText);

std::string formatIsoTimestamp(std::chrono::sys_seconds timestamp);

}  // namespace email_cleaner
