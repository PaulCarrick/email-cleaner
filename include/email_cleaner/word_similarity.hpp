#pragma once

#include <string>
#include <vector>

namespace email_cleaner {

// Splits a body into comparable words: lowercase, punctuation trimmed from each word, and every
// link replaced by "<link>" so tracking links do not count as differences. Numbers are kept.
std::vector<std::string> comparableWords(const std::string& body);

// The percentage (0 to 100) of words that line up in the same order in both bodies, measured
// against the longer body: the longest common word sequence divided by the longer word count.
// Spacing is ignored. When the result is certainly below minimumPercent, the comparison stops
// early and returns a value below minimumPercent.
int wordMatchPercent(const std::string& firstBody, const std::string& secondBody, int minimumPercent = 0);

}  // namespace email_cleaner
