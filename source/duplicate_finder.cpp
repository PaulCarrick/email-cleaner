#include "email_cleaner/duplicate_finder.hpp"

#include <algorithm>
#include <map>
#include <numeric>
#include <set>
#include <tuple>
#include <utility>

#include <openssl/sha.h>

#include "email_cleaner/body_similarity.hpp"
#include "email_cleaner/text_utilities.hpp"
#include "email_cleaner/word_similarity.hpp"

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

// Most bodies sent to Gemini in one request, and most pairs scored in one request.
constexpr std::size_t maximumPairsPerRequest = 20;

// SHA-256 checksum of the readable body, ignoring spacing and capitals. Only the body counts:
// sender, subject and date do not.
std::string computeContentKey(const EmailMessage& message) {
  const std::string normalized = normalizeWhitespace(message.bodyText);
  unsigned char digest[SHA256_DIGEST_LENGTH];
  SHA256(reinterpret_cast<const unsigned char*>(normalized.data()), normalized.size(), digest);
  return std::string(reinterpret_cast<const char*>(digest), sizeof(digest));
}

bool hasComparableContent(const EmailMessage& message) {
  return !normalizeWhitespace(message.bodyText).empty();
}

}  // namespace

DuplicateFinder::DuplicateFinder(std::string masterAccountName, ContentJudge* contentJudge, int matchThreshold,
                                 int smartMatchLevel)
  : masterAccountName(std::move(masterAccountName)),
    contentJudge(contentJudge),
    matchThreshold(matchThreshold),
    smartMatchLevel(smartMatchLevel) {}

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
  std::map<std::string, std::vector<std::size_t>> indexesByContentKey;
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
  // found on this computer and scored, one representative per distinct body: by the judge when
  // there is one, otherwise word by word. A score at or above the threshold is a match.
  std::vector<std::size_t> representatives;
  std::vector<std::string> bodies;
  for (const auto& [contentKey, indexes] : indexesByContentKey) {
    representatives.push_back(indexes.front());
    bodies.push_back(messages[indexes.front()].bodyText);
  }
  const auto candidatePairs = BodySimilarity().findSimilarPairs(bodies);
  // Scores of matching pairs, by representative positions, to report each copy's match.
  std::map<std::pair<std::size_t, std::size_t>, int> scoreByPair;
  const auto joinIfMatching = [&](std::size_t first, std::size_t second, int percent) {
    if (percent >= matchThreshold) {
      scoreByPair[{std::min(first, second), std::max(first, second)}] = percent;
      groups.join(representatives[first], representatives[second]);
    }
  };

  if (contentJudge == nullptr) {
    for (const auto& [first, second] : candidatePairs) {
      joinIfMatching(first, second,
                     wordMatchPercent(bodies[first], bodies[second], matchThreshold));
    }
  } else {
    // With a smart match level, the word-by-word score settles clear cases on this computer and
    // only the uncertain pairs (between the level and the threshold) go to the judge.
    std::vector<std::pair<std::size_t, std::size_t>> judgePairs;
    if (smartMatchLevel > 0) {
      for (const auto& [first, second] : candidatePairs) {
        const int words = wordMatchPercent(bodies[first], bodies[second], smartMatchLevel);
        if (words >= matchThreshold) {
          joinIfMatching(first, second, words);
        } else if (words >= smartMatchLevel) {
          judgePairs.emplace_back(first, second);
        }
      }
    } else {
      judgePairs = candidatePairs;
    }
    // Requests hold at most a dozen bodies and twenty pairs.
    std::size_t next = 0;
    while (next < judgePairs.size()) {
      std::vector<std::size_t> requestBodies;
      std::map<std::size_t, std::size_t> localIndexByPosition;
      std::vector<std::pair<std::size_t, std::size_t>> localPairs;
      std::vector<std::pair<std::size_t, std::size_t>> positionPairs;
      while (next < judgePairs.size() && localPairs.size() < maximumPairsPerRequest) {
        const auto [first, second] = judgePairs[next];
        const std::size_t newBodies = (localIndexByPosition.count(first) == 0 ? 1 : 0) +
                                      (localIndexByPosition.count(second) == 0 ? 1 : 0);
        if (!localPairs.empty() && requestBodies.size() + newBodies > maximumVariantsPerRequest) {
          break;
        }
        for (const std::size_t position : {first, second}) {
          if (localIndexByPosition.emplace(position, requestBodies.size()).second) {
            requestBodies.push_back(position);
          }
        }
        localPairs.emplace_back(localIndexByPosition.at(first), localIndexByPosition.at(second));
        positionPairs.emplace_back(first, second);
        ++next;
      }
      std::vector<EmailMessage> requestMessages;
      for (const std::size_t position : requestBodies) {
        requestMessages.push_back(messages[representatives[position]]);
      }
      const auto scores = contentJudge->scoreSimilarity(requestMessages, localPairs);
      for (std::size_t index = 0; index < positionPairs.size() && index < scores.size(); ++index) {
        joinIfMatching(positionPairs[index].first, positionPairs[index].second, scores[index]);
      }
    }
  }

  // Which representative stands for each message's body.
  std::vector<std::size_t> representativePositionByMessage(messages.size(), representatives.size());
  {
    std::size_t position = 0;
    for (const auto& [contentKey, indexes] : indexesByContentKey) {
      for (const std::size_t index : indexes) {
        representativePositionByMessage[index] = position;
      }
      ++position;
    }
  }
  // Identical bodies are 100%; a scored pair keeps its score; copies joined through another copy
  // are compared with the kept one word by word.
  const auto matchPercentBetween = [&](std::size_t copyIndex, std::size_t keeperIndex) {
    const std::size_t copyPosition = representativePositionByMessage[copyIndex];
    const std::size_t keeperPosition = representativePositionByMessage[keeperIndex];
    if (copyPosition == keeperPosition) {
      return 100;
    }
    const auto scored = scoreByPair.find({std::min(copyPosition, keeperPosition), std::max(copyPosition, keeperPosition)});
    if (scored != scoreByPair.end()) {
      return scored->second;
    }
    return wordMatchPercent(messages[copyIndex].bodyText, messages[keeperIndex].bodyText);
  };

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
        CleanupAction action;
        action.message = messages[memberIndex];
        action.reason = CleanupReason::Duplicate;
        action.keptMessageAccountName = messages[keeperIndex].accountName;
        action.keptMessageIdentifier = messages[keeperIndex].identifier;
        action.keptMessageFolderIdentifier = messages[keeperIndex].folderIdentifier;
        action.matchPercent = matchPercentBetween(memberIndex, keeperIndex);
        actions.push_back(std::move(action));
      }
    }
  }
  return actions;
}

}  // namespace email_cleaner
