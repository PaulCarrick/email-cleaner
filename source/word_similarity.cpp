#include "email_cleaner/word_similarity.hpp"

#include <algorithm>
#include <cctype>

#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

std::vector<std::string> comparableWords(const std::string& body) {
  std::vector<std::string> words;
  std::string current;
  const auto finishWord = [&] {
    if (current.empty()) {
      return;
    }
    if (current.rfind("http://", 0) == 0 || current.rfind("https://", 0) == 0 || current.rfind("www.", 0) == 0) {
      words.push_back("<link>");
    } else {
      // Trim punctuation at either end; keep inner characters such as in "e-mail" or "3.50".
      std::size_t start = 0;
      std::size_t end = current.size();
      while (start < end && std::ispunct(static_cast<unsigned char>(current[start]))) ++start;
      while (end > start && std::ispunct(static_cast<unsigned char>(current[end - 1]))) --end;
      if (end > start) {
        words.push_back(current.substr(start, end - start));
      }
    }
    current.clear();
  };
  for (const unsigned char character : toLowerCase(body)) {
    if (std::isspace(character)) {
      finishWord();
    } else {
      current.push_back(static_cast<char>(character));
    }
  }
  finishWord();
  return words;
}

int wordMatchPercent(const std::string& firstBody, const std::string& secondBody, int minimumPercent) {
  const auto first = comparableWords(firstBody);
  const auto second = comparableWords(secondBody);
  const long firstCount = static_cast<long>(first.size());
  const long secondCount = static_cast<long>(second.size());
  const long longer = std::max(firstCount, secondCount);
  if (longer == 0) {
    return 100;
  }

  // Myers' difference algorithm: finds the fewest insertions and deletions (D) between the word
  // lists, which gives the longest common sequence as (first + second - D) / 2. It is fast when
  // the bodies are similar, and stops once D is too large for the minimum to be reached.
  const long minimumCommon = (static_cast<long>(minimumPercent) * longer + 99) / 100;
  const long maximumDifferences = std::max(0L, firstCount + secondCount - 2 * minimumCommon);
  const long offset = maximumDifferences + 1;
  std::vector<long> furthest(static_cast<std::size_t>(2 * offset + 1), 0);
  for (long differences = 0; differences <= maximumDifferences; ++differences) {
    for (long diagonal = -differences; diagonal <= differences; diagonal += 2) {
      long x;
      if (diagonal == -differences ||
          (diagonal != differences && furthest[static_cast<std::size_t>(offset + diagonal - 1)] <
                                        furthest[static_cast<std::size_t>(offset + diagonal + 1)])) {
        x = furthest[static_cast<std::size_t>(offset + diagonal + 1)];
      } else {
        x = furthest[static_cast<std::size_t>(offset + diagonal - 1)] + 1;
      }
      long y = x - diagonal;
      while (x < firstCount && y < secondCount && first[static_cast<std::size_t>(x)] == second[static_cast<std::size_t>(y)]) {
        ++x;
        ++y;
      }
      furthest[static_cast<std::size_t>(offset + diagonal)] = x;
      if (x >= firstCount && y >= secondCount) {
        const long common = (firstCount + secondCount - differences) / 2;
        return static_cast<int>(common * 100 / longer);
      }
    }
  }
  return std::max(0, minimumPercent - 1);
}

}  // namespace email_cleaner
