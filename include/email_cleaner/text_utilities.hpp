#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace email_cleaner {

std::string toLowerCase(std::string_view text);

// Lowercases and collapses all runs of whitespace to one space, trimming both ends.
std::string normalizeWhitespace(std::string_view text);

// Stable 64-bit FNV-1a hash.
std::uint64_t computeStableHash(std::string_view text);

}  // namespace email_cleaner
