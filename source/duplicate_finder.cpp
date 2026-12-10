#include "email_cleaner/duplicate_finder.hpp"

#include <algorithm>
#include <map>
#include <numeric>
#include <tuple>
#include <utility>

#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

namespace {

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

std::uint64_t computeContentKey(const EmailMessage& message) {
  const std::string combined = toLowerCase(message.senderAddress) + '\n' + normalizeWhitespace(message.subject) +
                               '\n' + normalizeWhitespace(message.bodyText);
  return computeStableHash(combined);
}

bool hasComparableContent(const EmailMessage& message) {
  return !normalizeWhitespace(message.subject).empty() || !normalizeWhitespace(message.bodyText).empty();
}

}  // namespace

DuplicateFinder::DuplicateFinder(std::string masterAccountName, std::chrono::minutes timeWindow)
  : masterAccountName(std::move(masterAccountName)), timeWindow(timeWindow) {}

bool DuplicateFinder::isPreferredKeeper(const EmailMessage& candidate, const EmailMessage& current) const {
  const bool candidateInMaster = candidate.accountName == masterAccountName;
  const bool currentInMaster = current.accountName == masterAccountName;
  if (candidateInMaster != currentInMaster) {
    return candidateInMaster;
  }
  // Oldest copy wins; ties are broken deterministically so repeated runs agree.
  return std::tie(candidate.receivedTime, candidate.accountName, candidate.identifier) <
         std::tie(current.receivedTime, current.accountName, current.identifier);
}

std::vector<CleanupAction> DuplicateFinder::findDuplicates(const std::vector<EmailMessage>& messages) const {
  DisjointSets groups(messages.size());

  // Rule 1: identical Internet Message-ID means the same email was delivered more than once.
  std::map<std::string, std::size_t> firstIndexByMessageIdentifier;
  for (std::size_t index = 0; index < messages.size(); ++index) {
    const auto& messageIdentifier = messages[index].internetMessageIdentifier;
    if (messageIdentifier.empty()) {
      continue;
    }
    const auto [iterator, inserted] = firstIndexByMessageIdentifier.emplace(messageIdentifier, index);
    if (!inserted) {
      groups.join(index, iterator->second);
    }
  }

  // Rule 2: same sender, subject and body received within the time window of the first copy.
  std::map<std::uint64_t, std::vector<std::size_t>> indexesByContentKey;
  for (std::size_t index = 0; index < messages.size(); ++index) {
    if (hasComparableContent(messages[index])) {
      indexesByContentKey[computeContentKey(messages[index])].push_back(index);
    }
  }
  for (auto& [contentKey, indexes] : indexesByContentKey) {
    std::sort(indexes.begin(), indexes.end(), [&](std::size_t first, std::size_t second) {
      return messages[first].receivedTime < messages[second].receivedTime;
    });
    std::size_t clusterStart = 0;
    for (std::size_t position = 1; position < indexes.size(); ++position) {
      const auto elapsed = messages[indexes[position]].receivedTime - messages[indexes[clusterStart]].receivedTime;
      if (elapsed <= timeWindow) {
        groups.join(indexes[position], indexes[clusterStart]);
      } else {
        clusterStart = position;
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
      if (memberIndex == keeperIndex) {
        continue;
      }
      actions.push_back(CleanupAction{
        messages[memberIndex],
        CleanupReason::Duplicate,
        messages[keeperIndex].accountName,
        messages[keeperIndex].identifier,
      });
    }
  }
  return actions;
}

}  // namespace email_cleaner
