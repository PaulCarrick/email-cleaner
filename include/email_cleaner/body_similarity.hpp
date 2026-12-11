#pragma once

#include <string>
#include <utility>
#include <vector>

namespace email_cleaner {

// Finds pairs of email bodies that look alike, without comparing every pair: each body becomes a
// set of three-word phrases (links and numbers are blanked out first), each set gets a MinHash
// signature, and locality-sensitive hashing picks the pairs worth comparing. Only pairs whose
// estimated overlap reaches the threshold are returned.
class BodySimilarity {
public:
  explicit BodySimilarity(double minimumOverlap = 0.5);

  // Returns pairs of indexes into bodies, each pair with the smaller index first.
  std::vector<std::pair<std::size_t, std::size_t>> findSimilarPairs(const std::vector<std::string>& bodies) const;

  // Lowercases, blanks out links and numbers, and splits into words; exposed for tests.
  static std::vector<std::string> tokenize(const std::string& body);

private:
  double minimumOverlap;
};

}  // namespace email_cleaner
