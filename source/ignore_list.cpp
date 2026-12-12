#include "email_cleaner/ignore_list.hpp"

#include <algorithm>
#include <fstream>
#include <map>

#include <nlohmann/json.hpp>

#include "email_cleaner/time_utilities.hpp"

namespace email_cleaner {

std::filesystem::path ignoreListPath(const Settings& settings) {
  return settings.moveLogPath.parent_path() / "ignored-matches.json";
}

std::string messageIdentityKey(const EmailMessage& message) {
  if (!message.internetMessageIdentifier.empty()) {
    return message.accountName + "|" + message.internetMessageIdentifier;
  }
  return message.accountName + "|" + message.folderPath + "|" + formatIsoTimestamp(message.receivedTime) + "|" +
         message.subject;
}

IgnoreList::IgnoreList(std::filesystem::path filePath) : filePath(std::move(filePath)) {
  std::ifstream stream(this->filePath);
  if (!stream) {
    return;
  }
  const auto document = nlohmann::json::parse(stream, nullptr, false);
  if (!document.is_object()) {
    return;
  }
  for (const auto& group : document.value("duplicateGroups", nlohmann::json::array())) {
    ignoredGroups.push_back(group.get<std::set<std::string>>());
  }
  for (const auto& key : document.value("verificationCodes", nlohmann::json::array())) {
    ignoredCodes.insert(key.get<std::string>());
  }
  for (const auto& key : document.value("ruleMatches", nlohmann::json::array())) {
    ignoredRuleMatches.insert(key.get<std::string>());
  }
}

void IgnoreList::ignore(const std::string& kind, const std::vector<std::string>& keys) {
  if (kind == "rule") {
    ignoredRuleMatches.insert(keys.begin(), keys.end());
  } else if (kind == "verificationCode") {
    ignoredCodes.insert(keys.begin(), keys.end());
  } else {
    ignoredGroups.emplace_back(keys.begin(), keys.end());
  }
  save();
}

void IgnoreList::stopIgnoring(const std::string& kind, const std::vector<std::string>& keys) {
  if (kind == "rule") {
    for (const auto& key : keys) {
      ignoredRuleMatches.erase(key);
    }
  } else if (kind == "verificationCode") {
    for (const auto& key : keys) {
      ignoredCodes.erase(key);
    }
  } else {
    const std::set<std::string> group(keys.begin(), keys.end());
    ignoredGroups.erase(std::remove(ignoredGroups.begin(), ignoredGroups.end(), group), ignoredGroups.end());
  }
  save();
}

bool IgnoreList::isIgnoredPair(const std::string& firstKey, const std::string& secondKey) const {
  for (const auto& group : ignoredGroups) {
    if (group.count(firstKey) != 0 && group.count(secondKey) != 0) {
      return true;
    }
  }
  return false;
}

bool IgnoreList::isIgnoredCode(const std::string& key) const {
  return ignoredCodes.count(key) != 0;
}

bool IgnoreList::isIgnoredRuleMatch(const std::string& ruleName, const std::string& key) const {
  return ignoredRuleMatches.count(ruleName + "|" + key) != 0;
}

std::vector<CleanupAction> IgnoreList::removeIgnored(const std::vector<CleanupAction>& actions,
                                                     const std::vector<EmailMessage>& messages) const {
  if (ignoredGroups.empty() && ignoredCodes.empty() && ignoredRuleMatches.empty()) {
    return actions;
  }
  std::map<std::pair<std::string, std::string>, const EmailMessage*> messageByIdentifier;
  for (const auto& message : messages) {
    messageByIdentifier[{message.accountName, message.identifier}] = &message;
  }
  std::vector<CleanupAction> kept;
  for (const auto& action : actions) {
    const std::string key = messageIdentityKey(action.message);
    if (action.reason == CleanupReason::Rule) {
      if (!isIgnoredRuleMatch(action.ruleName, key)) {
        kept.push_back(action);
      }
      continue;
    }
    if (action.reason == CleanupReason::OldVerificationCode) {
      if (!isIgnoredCode(key)) {
        kept.push_back(action);
      }
      continue;
    }
    const auto keeper = messageByIdentifier.find({action.keptMessageAccountName, action.keptMessageIdentifier});
    if (keeper != messageByIdentifier.end() && isIgnoredPair(key, messageIdentityKey(*keeper->second))) {
      continue;
    }
    kept.push_back(action);
  }
  return kept;
}

void IgnoreList::save() const {
  nlohmann::json document = {{"duplicateGroups", nlohmann::json::array()},
                             {"verificationCodes", ignoredCodes},
                             {"ruleMatches", ignoredRuleMatches}};
  for (const auto& group : ignoredGroups) {
    document["duplicateGroups"].push_back(group);
  }
  if (filePath.has_parent_path()) {
    std::filesystem::create_directories(filePath.parent_path());
  }
  const auto temporaryPath = filePath.string() + ".saving";
  {
    std::ofstream stream(temporaryPath, std::ios::trunc);
    stream << document.dump(2);
  }
  std::filesystem::rename(temporaryPath, filePath);
}

}  // namespace email_cleaner
