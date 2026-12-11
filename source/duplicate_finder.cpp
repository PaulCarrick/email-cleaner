#include "email_cleaner/duplicate_finder.hpp"

#include <algorithm>
#include <map>
#include <numeric>
#include <set>
#include <tuple>
#include <utility>

#include "email_cleaner/body_similarity.hpp"
#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

namespace {

// Most emails Gemini compares in one request.
constexpr std::size_t maximumVariantsPerRequest = 12;

// Union-find over message indexes, used to merge the groups found by each matching rule.
class DisjointSets {
public:
  explicit DisjointSets(std::size_t count) : parents(count) {
    std::iota(parents.begin(), parents.end(), 0);
  }

  std::size_t findRoot(std::size_t index) {
    while (parents[index] != index) {
      parents[index] = parents[parents[index]];
      index = parents[index];
    }
    return index;
  }

  void join(std::size_t first, std::size_t second) {
    parents[findRoot(first)] = findRoot(second);
  }

private:
  std::vector<std::size_t> parents;
};

// Only the readable body counts: sender, subject and date do not.
std::uint64_t computeContentKey(const EmailMessage& message) {
  return computeStableHash(normalizeWhitespace(message.bodyText));
}

bool hasComparableContent(const EmailMessage& message) {
  return !normalizeWhitespace(message.bodyText).empty();
}

}  // namespace

DuplicateFinder::DuplicateFinder(std::string masterAccountName, ContentJudge* contentJudge)
  : masterAccountName(std::move(masterAccountName)), contentJudge(contentJudge) {}

bool DuplicateFinder::isPreferredKeeper(const EmailMessage& candidate, const EmailMessage& current) const {
  const bool candidateInMaster = candidate.accountName == masterAccountName;
  const bool currentInMaster = current.accountName == masterAccountName;
  if (candidateInMaster != currentInMaster) {
    return candidateInMaster;
  }
  // Oldest copy wins; ties are broken deterministically so repeated runs agree.
  return std::tie(candidate.receivedTime, candidate.accountName, candidate.folderPath, candidate.identifier) <
         std::tie(current.receivedTime, current.accountName, current.folderPath, current.identifier);
}

std::vector<CleanupAction> DuplicateFinder::findDuplicates(const std::vector<EmailMessage>& messages) const {
  DisjointSets groups(messages.size());

  // Rule 1: identical bodies, ignoring case and whitespace.
  std::map<std::uint64_t, std::vector<std::size_t>> indexesByContentKey;
  for (std::size_t index = 0; index < messages.size(); ++index) {
    if (hasComparableContent(messages[index])) {
      indexesByContentKey[computeContentKey(messages[index])].push_back(index);
    }
  }
  for (const auto& [contentKey, indexes] : indexesByContentKey) {
    for (std::size_t position = 1; position < indexes.size(); ++position) {
      groups.join(indexes[position], indexes.front());
    }
  }

  // Rule 2: bodies that look alike but are not identical (tracking links, names, footers) are
  // found on this computer, and only those are sent to the judge, one representative per body.
  if (contentJudge != nullptr) {
    std::vector<std::size_t> representatives;
    std::vector<std::string> bodies;
    for (const auto& [contentKey, indexes] : indexesByContentKey) {
      representatives.push_back(indexes.front());
      bodies.push_back(messages[indexes.front()].bodyText);
    }
    DisjointSets lookAlikes(representatives.size());
    for (const auto& [first, second] : BodySimilarity().findSimilarPairs(bodies)) {
      lookAlikes.join(first, second);
    }
    std::map<std::size_t, std::vector<std::size_t>> positionsByRoot;
    for (std::size_t position = 0; position < representatives.size(); ++position) {
      positionsByRoot[lookAlikes.findRoot(position)].push_back(position);
    }
    for (const auto& [root, positions] : positionsByRoot) {
      for (std::size_t begin = 0; begin + 1 < positions.size(); begin += maximumVariantsPerRequest) {
        const std::size_t end = std::min(begin + maximumVariantsPerRequest, positions.size());
        if (end - begin < 2) {
          continue;
        }
        std::vector<EmailMessage> variants;
        for (std::size_t offset = begin; offset < end; ++offset) {
          variants.push_back(messages[representatives[positions[offset]]]);
        }
        for (const auto& sameGroup : contentJudge->groupSameContent(variants)) {
          for (std::size_t member = 1; member < sameGroup.size(); ++member) {
            groups.join(representatives[positions[begin + sameGroup[member]]],
                        representatives[positions[begin + sameGroup.front()]]);
          }
        }
      }
    }
  }

  std::map<std::size_t, std::vector<std::size_t>> membersByRoot;
  for (std::size_t index = 0; index < messages.size(); ++index) {
    membersByRoot[groups.findRoot(index)].push_back(index);
  }

  std::vector<CleanupAction> actions;
  for (const auto& [root, members] : membersByRoot) {
    if (members.size() < 2) {
      continue;
    }
    std::size_t keeperIndex = members.front();
    for (const std::size_t memberIndex : members) {
      if (isPreferredKeeper(messages[memberIndex], messages[keeperIndex])) {
        keeperIndex = memberIndex;
      }
    }
    for (const std::size_t memberIndex : members) {
      if (memberIndex != keeperIndex) {
        actions.push_back(CleanupAction{messages[memberIndex], CleanupReason::Duplicate,
                                        messages[keeperIndex].accountName, messages[keeperIndex].identifier});
      }
    }
  }
  return actions;
}

}  // namespace email_cleaner
