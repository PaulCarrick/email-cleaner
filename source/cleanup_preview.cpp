#include "email_cleaner/cleanup_preview.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <stdexcept>
#include <utility>

#include "email_cleaner/ignore_list.hpp"
#include "email_cleaner/rule_engine.hpp"
#include "email_cleaner/time_utilities.hpp"

namespace email_cleaner {

namespace {

constexpr std::size_t previewLineCount = 4;
constexpr std::size_t maximumLineLength = 160;
constexpr int planVersion = 1;

std::string trim(const std::string& text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) {
    return {};
  }
  const auto last = text.find_last_not_of(" \t\r\n");
  return text.substr(first, last - first + 1);
}

std::string shorten(const std::string& text) {
  if (text.size() <= maximumLineLength) {
    return text;
  }
  std::size_t end = maximumLineLength;
  while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
    --end;
  }
  return text.substr(0, end) + "…";
}

nlohmann::json describeCopy(const EmailMessage& message, const Settings& settings, bool kept) {
  std::string accountAddress = message.accountName;
  for (const auto& account : settings.accounts) {
    if (account.name == message.accountName) {
      accountAddress = account.emailAddress;
    }
  }
  return {
    {"account", message.accountName},
    {"accountAddress", accountAddress},
    {"sender", message.senderAddress},
    {"subject", message.subject},
    {"folder", message.folderPath},
    {"received", formatIsoTimestamp(message.receivedTime)},
    {"kept", kept},
  };
}

nlohmann::json actionToJson(const CleanupAction& action) {
  const EmailMessage& message = action.message;
  return {
    {"reason", action.reason == CleanupReason::Duplicate ? "duplicate"
               : action.reason == CleanupReason::Rule  ? "rule"
                                                       : "verificationCode"},
    {"ruleName", action.ruleName},
    {"ruleAction", describeRuleAction(action.ruleAction)},
    {"ruleFolder", action.ruleFolder},
    {"keptMessageAccountName", action.keptMessageAccountName},
    {"keptMessageIdentifier", action.keptMessageIdentifier},
    {"keptMessageFolderIdentifier", action.keptMessageFolderIdentifier},
    {"matchPercent", action.matchPercent},
    {"identifier", message.identifier},
    {"accountName", message.accountName},
    {"folderIdentifier", message.folderIdentifier},
    {"folderPath", message.folderPath},
    {"internetMessageIdentifier", message.internetMessageIdentifier},
    {"senderAddress", message.senderAddress},
    {"subject", message.subject},
    {"receivedTime", formatIsoTimestamp(message.receivedTime)},
    {"isRead", message.isRead},
  };
}

CleanupAction actionFromJson(const nlohmann::json& document) {
  CleanupAction action;
  const std::string reason = document.at("reason").get<std::string>();
  action.reason = reason == "duplicate" ? CleanupReason::Duplicate
                  : reason == "rule"    ? CleanupReason::Rule
                                        : CleanupReason::OldVerificationCode;
  action.ruleName = document.value("ruleName", std::string());
  action.ruleAction = parseRuleAction(document.value("ruleAction", std::string("move")));
  action.ruleFolder = document.value("ruleFolder", std::string());
  action.keptMessageAccountName = document.value("keptMessageAccountName", std::string());
  action.keptMessageIdentifier = document.value("keptMessageIdentifier", std::string());
  action.keptMessageFolderIdentifier = document.value("keptMessageFolderIdentifier", std::string());
  action.matchPercent = document.value("matchPercent", 100);
  EmailMessage& message = action.message;
  message.identifier = document.at("identifier").get<std::string>();
  message.accountName = document.at("accountName").get<std::string>();
  message.folderIdentifier = document.value("folderIdentifier", std::string());
  message.folderPath = document.value("folderPath", std::string());
  message.internetMessageIdentifier = document.value("internetMessageIdentifier", std::string());
  message.senderAddress = document.value("senderAddress", std::string());
  message.subject = document.value("subject", std::string());
  message.receivedTime = parseIsoTimestamp(document.at("receivedTime").get<std::string>());
  message.isRead = document.value("isRead", false);
  return action;
}

}  // namespace

std::vector<std::string> firstBodyLines(const std::string& bodyText, std::size_t lineCount) {
  std::vector<std::string> lines;
  std::size_t position = 0;
  while (position <= bodyText.size() && lines.size() < lineCount) {
    const auto end = bodyText.find('\n', position);
    const std::string line = trim(bodyText.substr(position, end == std::string::npos ? std::string::npos : end - position));
    if (!line.empty()) {
      lines.push_back(shorten(line));
    }
    if (end == std::string::npos) {
      break;
    }
    position = end + 1;
  }
  return lines;
}

std::vector<PreviewEntry> buildPreviewEntries(const std::vector<CleanupAction>& actions,
                                              const std::vector<EmailMessage>& messages, const Settings& settings) {
  std::map<std::pair<std::string, std::string>, const EmailMessage*> messageByKey;
  for (const auto& message : messages) {
    messageByKey[{message.accountName, message.identifier}] = &message;
  }

  // Duplicate groups in the order their first moved copy appears, then the verification codes.
  std::vector<std::pair<std::string, std::string>> groupOrder;
  std::map<std::pair<std::string, std::string>, std::vector<std::size_t>> copiesByKeeper;
  std::vector<PreviewEntry> codeEntries;
  std::vector<PreviewEntry> ruleEntries;
  for (std::size_t index = 0; index < actions.size(); ++index) {
    const auto& action = actions[index];
    if (action.reason == CleanupReason::Duplicate) {
      const auto keeper = std::make_pair(action.keptMessageAccountName, action.keptMessageIdentifier);
      if (copiesByKeeper.count(keeper) == 0) {
        groupOrder.push_back(keeper);
      }
      copiesByKeeper[keeper].push_back(index);
    } else if (action.reason == CleanupReason::Rule) {
      auto details = describeCopy(action.message, settings, false);
      details["ruleName"] = action.ruleName;
      details["action"] = describeRuleAction(action.ruleAction);
      details["destinationFolder"] = action.ruleFolder;
      ruleEntries.push_back(
        {"rule", details, {index}, {action.ruleName + "|" + messageIdentityKey(action.message)}});
    } else {
      codeEntries.push_back(
        {"verificationCode", describeCopy(action.message, settings, false), {index}, {messageIdentityKey(action.message)}});
    }
  }

  std::vector<PreviewEntry> entries;
  for (const auto& keeperKey : groupOrder) {
    const auto& copyIndexes = copiesByKeeper.at(keeperKey);
    const auto keeperIterator = messageByKey.find(keeperKey);
    const bool keeperKnown = keeperIterator != messageByKey.end();
    const EmailMessage& keeper = keeperKnown ? *keeperIterator->second : actions[copyIndexes.front()].message;

    nlohmann::json copiesDocument = nlohmann::json::array();
    copiesDocument.push_back(describeCopy(keeper, settings, true));
    for (const std::size_t copyIndex : copyIndexes) {
      auto copyDocument = describeCopy(actions[copyIndex].message, settings, false);
      copyDocument["matchPercent"] = actions[copyIndex].matchPercent;
      copiesDocument.push_back(std::move(copyDocument));
    }
    nlohmann::json accounts = nlohmann::json::array();
    for (const auto& copy : copiesDocument) {
      if (std::find(accounts.begin(), accounts.end(), copy["accountAddress"]) == accounts.end()) {
        accounts.push_back(copy["accountAddress"]);
      }
    }
    std::vector<std::string> messageKeys = {messageIdentityKey(keeper)};
    for (const std::size_t copyIndex : copyIndexes) {
      messageKeys.push_back(messageIdentityKey(actions[copyIndex].message));
    }
    entries.push_back({"duplicate",
                       {{"accounts", accounts},
                        {"bodyLines", firstBodyLines(keeperKnown ? keeper.bodyText : std::string(), previewLineCount)},
                        {"copies", copiesDocument}},
                       copyIndexes,
                       messageKeys});
  }
  entries.insert(entries.end(), codeEntries.begin(), codeEntries.end());
  entries.insert(entries.end(), ruleEntries.begin(), ruleEntries.end());
  return entries;
}

nlohmann::json buildPreview(const std::vector<CleanupAction>& actions, const std::vector<EmailMessage>& messages,
                            const Settings& settings) {
  nlohmann::json groups = nlohmann::json::array();
  nlohmann::json verificationCodes = nlohmann::json::array();
  nlohmann::json ruleMatches = nlohmann::json::array();
  std::size_t duplicateCount = 0;
  for (const auto& entry : buildPreviewEntries(actions, messages, settings)) {
    if (entry.kind == "duplicate") {
      groups.push_back(entry.details);
      duplicateCount += entry.actionIndexes.size();
    } else if (entry.kind == "rule") {
      ruleMatches.push_back(entry.details);
    } else {
      verificationCodes.push_back(entry.details);
    }
  }
  return {
    {"duplicateGroups", groups},
    {"duplicateCount", duplicateCount},
    {"verificationCodes", verificationCodes},
    {"ruleMatches", ruleMatches},
    {"moveCount", actions.size()},
  };
}

std::filesystem::path previewPlanPath(const Settings& settings) {
  return settings.moveLogPath.parent_path() / "preview-plan.json";
}

void savePreviewPlan(const std::filesystem::path& planPath, const std::vector<CleanupAction>& actions) {
  nlohmann::json document = {
    {"version", planVersion},
    {"createdAt", formatIsoTimestamp(std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()))},
    {"actions", nlohmann::json::array()},
  };
  for (const auto& action : actions) {
    document["actions"].push_back(actionToJson(action));
  }
  if (planPath.has_parent_path()) {
    std::filesystem::create_directories(planPath.parent_path());
  }
  std::ofstream stream(planPath, std::ios::trunc);
  stream << document.dump();
  if (!stream) {
    throw std::runtime_error("Cannot save the preview to " + planPath.string());
  }
}

std::vector<CleanupAction> loadPreviewPlan(const std::filesystem::path& planPath) {
  std::ifstream stream(planPath);
  if (!stream) {
    throw std::runtime_error("There is no preview to move. Run a preview first.");
  }
  const auto document = nlohmann::json::parse(stream);
  if (document.value("version", 0) != planVersion) {
    throw std::runtime_error("The saved preview is from another version. Run the preview again.");
  }
  std::vector<CleanupAction> actions;
  for (const auto& actionDocument : document.at("actions")) {
    actions.push_back(actionFromJson(actionDocument));
  }
  return actions;
}

}  // namespace email_cleaner
