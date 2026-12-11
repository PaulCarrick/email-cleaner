#include "email_cleaner/cleanup_preview.hpp"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <stdexcept>
#include <utility>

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
    {"reason", action.reason == CleanupReason::Duplicate ? "duplicate" : "verificationCode"},
    {"keptMessageAccountName", action.keptMessageAccountName},
    {"keptMessageIdentifier", action.keptMessageIdentifier},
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
  action.reason =
    document.at("reason").get<std::string>() == "duplicate" ? CleanupReason::Duplicate : CleanupReason::OldVerificationCode;
  action.keptMessageAccountName = document.value("keptMessageAccountName", std::string());
  action.keptMessageIdentifier = document.value("keptMessageIdentifier", std::string());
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

nlohmann::json buildPreview(const std::vector<CleanupAction>& actions, const std::vector<EmailMessage>& messages,
                            const Settings& settings) {
  std::map<std::pair<std::string, std::string>, const EmailMessage*> messageByKey;
  for (const auto& message : messages) {
    messageByKey[{message.accountName, message.identifier}] = &message;
  }

  // Groups in the order their first moved copy appears.
  std::vector<std::pair<std::string, std::string>> groupOrder;
  std::map<std::pair<std::string, std::string>, std::vector<const CleanupAction*>> copiesByKeeper;
  nlohmann::json verificationCodes = nlohmann::json::array();
  for (const auto& action : actions) {
    if (action.reason == CleanupReason::Duplicate) {
      const auto keeper = std::make_pair(action.keptMessageAccountName, action.keptMessageIdentifier);
      if (copiesByKeeper.count(keeper) == 0) {
        groupOrder.push_back(keeper);
      }
      copiesByKeeper[keeper].push_back(&action);
    } else {
      verificationCodes.push_back(describeCopy(action.message, settings, false));
    }
  }

  nlohmann::json groups = nlohmann::json::array();
  std::size_t duplicateCount = 0;
  for (const auto& keeperKey : groupOrder) {
    const auto& copies = copiesByKeeper.at(keeperKey);
    const auto keeperIterator = messageByKey.find(keeperKey);
    const EmailMessage& keeper = keeperIterator != messageByKey.end() ? *keeperIterator->second : copies.front()->message;

    nlohmann::json copiesDocument = nlohmann::json::array();
    copiesDocument.push_back(describeCopy(keeper, settings, true));
    for (const auto* copy : copies) {
      copiesDocument.push_back(describeCopy(copy->message, settings, false));
      ++duplicateCount;
    }
    nlohmann::json accounts = nlohmann::json::array();
    for (const auto& copy : copiesDocument) {
      if (std::find(accounts.begin(), accounts.end(), copy["accountAddress"]) == accounts.end()) {
        accounts.push_back(copy["accountAddress"]);
      }
    }
    const auto bodySource = keeperIterator != messageByKey.end() ? keeper.bodyText : std::string();
    groups.push_back({
      {"accounts", accounts},
      {"bodyLines", firstBodyLines(bodySource, previewLineCount)},
      {"copies", copiesDocument},
    });
  }

  return {
    {"duplicateGroups", groups},
    {"duplicateCount", duplicateCount},
    {"verificationCodes", verificationCodes},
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
