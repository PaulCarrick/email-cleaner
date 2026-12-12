#include "email_cleaner/body_similarity.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <limits>
#include <map>
#include <set>

#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

namespace {

constexpr std::size_t phraseLength = 3;
constexpr std::size_t bandCount = 16;
constexpr std::size_t rowsPerBand = 4;
constexpr std::size_t signatureLength = bandCount * rowsPerBand;
// Bodies with fewer phrases than this are too short to judge by overlap.
constexpr std::size_t minimumPhraseCount = 8;

std::uint64_t mix(std::uint64_t value) {
  // SplitMix64 finalizer: spreads one phrase hash into independent-looking hash functions.
  value += 0x9E3779B97F4A7C15ULL;
  value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
  value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
  return value ^ (value >> 31);
}

using Signature = std::array<std::uint64_t, signatureLength>;

std::set<std::uint64_t> phraseHashes(const std::vector<std::string>& words) {
  std::set<std::uint64_t> hashes;
  if (words.size() < phraseLength) {
    return hashes;
  }
  for (std::size_t start = 0; start + phraseLength <= words.size(); ++start) {
    std::string phrase = words[start];
    for (std::size_t offset = 1; offset < phraseLength; ++offset) {
      phrase += ' ' + words[start + offset];
    }
    hashes.insert(computeStableHash(phrase));
  }
  return hashes;
}

Signature computeSignature(const std::set<std::uint64_t>& hashes) {
  Signature signature;
  signature.fill(std::numeric_limits<std::uint64_t>::max());
  for (const std::uint64_t hash : hashes) {
    for (std::size_t function = 0; function < signatureLength; ++function) {
      signature[function] = std::min(signature[function], mix(hash ^ (0x5851F42D4C957F2DULL * (function + 1))));
    }
  }
  return signature;
}

double estimateOverlap(const Signature& first, const Signature& second) {
  std::size_t equal = 0;
  for (std::size_t function = 0; function < signatureLength; ++function) {
    equal += first[function] == second[function] ? 1 : 0;
  }
  return static_cast<double>(equal) / signatureLength;
}

}  // namespace

BodySimilarity::BodySimilarity(double minimumOverlap) : minimumOverlap(minimumOverlap) {}

std::vector<std::string> BodySimilarity::tokenize(const std::string& body) {
  std::vector<std::string> words;
  std::string current;
  const auto finishWord = [&] {
    if (current.empty()) {
      return;
    }
    if (current.rfind("http", 0) == 0 || current.rfind("www.", 0) == 0) {
      current = "<link>";
    } else if (std::any_of(current.begin(), current.end(), [](unsigned char character) { return std::isdigit(character); })) {
      current = "<number>";
    }
    words.push_back(current);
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

std::vector<std::pair<std::size_t, std::size_t>> BodySimilarity::findSimilarPairs(
  const std::vector<std::string>& bodies) const {
  std::vector<Signature> signatures(bodies.size());
  std::vector<bool> usable(bodies.size(), false);
  for (std::size_t index = 0; index < bodies.size(); ++index) {
    const auto hashes = phraseHashes(tokenize(bodies[index]));
    if (hashes.size() >= minimumPhraseCount) {
      signatures[index] = computeSignature(hashes);
      usable[index] = true;
    }
  }

  // Bodies that agree on every row of any band land in the same bucket and become candidates.
  std::set<std::pair<std::size_t, std::size_t>> candidates;
  for (std::size_t band = 0; band < bandCount; ++band) {
    std::map<std::uint64_t, std::vector<std::size_t>> buckets;
    for (std::size_t index = 0; index < bodies.size(); ++index) {
      if (!usable[index]) {
        continue;
      }
      std::uint64_t bandHash = band;
      for (std::size_t row = 0; row < rowsPerBand; ++row) {
        bandHash = mix(bandHash ^ signatures[index][band * rowsPerBand + row]);
      }
      buckets[bandHash].push_back(index);
    }
    for (const auto& [bandHash, members] : buckets) {
      for (std::size_t first = 0; first < members.size(); ++first) {
        for (std::size_t second = first + 1; second < members.size(); ++second) {
          candidates.emplace(members[first], members[second]);
        }
      }
    }
  }

  std::vector<std::pair<std::size_t, std::size_t>> similar;
  for (const auto& [first, second] : candidates) {
    if (estimateOverlap(signatures[first], signatures[second]) >= minimumOverlap) {
      similar.emplace_back(first, second);
    }
  }
  return similar;
}

}  // namespace email_cleaner
