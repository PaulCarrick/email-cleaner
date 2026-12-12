#include "email_cleaner/rule_engine.hpp"

#include <algorithm>
#include <optional>
#include <set>
#include <stdexcept>
#include <utility>

#include "email_cleaner/text_utilities.hpp"

namespace email_cleaner {

namespace {

// True when text contains any of the comma-separated values, ignoring case and spacing.
bool containsAny(const std::string& text, const std::string& values) {
  const std::string haystack = normalizeWhitespace(text);
  std::size_t position = 0;
  while (position <= values.size()) {
    const auto comma = values.find(',', position);
    const std::string value =
      normalizeWhitespace(values.substr(position, comma == std::string::npos ? std::string::npos : comma - position));
    if (!value.empty() && haystack.find(value) != std::string::npos) {
      return true;
    }
    if (comma == std::string::npos) {
      break;
    }
    position = comma + 1;
  }
  return false;
}

}  // namespace

RuleActionType parseRuleAction(const std::string& text) {
  if (text == "delete") return RuleActionType::Delete;
  if (text == "archive") return RuleActionType::Archive;
  if (text == "junk") return RuleActionType::Junk;
  return RuleActionType::Move;
}

std::string describeRuleAction(RuleActionType action) {
  switch (action) {
    case RuleActionType::Delete: return "delete";
    case RuleActionType::Archive: return "archive";
    case RuleActionType::Junk: return "junk";
    case RuleActionType::Move: return "move";
  }
  return "move";
}

RuleEngine::RuleEngine(std::vector<MailRule> rules, std::chrono::sys_seconds currentTime)
  : rules(std::move(rules)), currentTime(currentTime) {}

bool RuleEngine::matches(const MailRule& rule, const EmailMessage& message) const {
  if (!rule.enabled || rule.conditions.empty()) {
    return false;
  }
  if (!rule.accounts.empty() &&
      std::find(rule.accounts.begin(), rule.accounts.end(), message.accountName) == rule.accounts.end()) {
    return false;
  }
  for (const auto& condition : rule.conditions) {
    bool satisfied = false;
    if (condition.field == "sender") {
      satisfied = containsAny(message.senderAddress + " " + message.senderName, condition.value);
    } else if (condition.field == "recipient") {
      satisfied = containsAny(message.recipients, condition.value);
    } else if (condition.field == "subject") {
      satisfied = containsAny(message.subject, condition.value);
    } else if (condition.field == "body") {
      satisfied = containsAny(message.bodyText, condition.value);
    } else if (condition.field == "olderThanDays") {
      try {
        satisfied = currentTime - message.receivedTime > std::chrono::days(std::stoi(condition.value));
      } catch (const std::exception&) {
        satisfied = false;
      }
    } else if (condition.field == "flagged") {
      satisfied = message.isFlagged == (toLowerCase(condition.value) != "false");
    } else if (condition.field == "hasAttachments") {
      satisfied = message.hasAttachments == (toLowerCase(condition.value) != "false");
    }
    if (!satisfied) {
      return false;
    }
  }
  return true;
}

std::vector<CleanupAction> RuleEngine::apply(const std::vector<EmailMessage>& messages) const {
  std::vector<CleanupAction> actions;
  for (const auto& message : messages) {
    std::optional<CleanupAction> chosen;
    for (const auto& rule : rules) {
      if (!matches(rule, message)) {
        continue;
      }
      const RuleActionType action = parseRuleAction(rule.action);
      // Leave emails that are already where the rule would put them.
      const std::string folder = toLowerCase(message.folderPath);
      const bool alreadyThere = (action == RuleActionType::Move && folder == toLowerCase(rule.folder)) ||
                                (action == RuleActionType::Archive && (folder == "archive" || folder == "archives"));
      if (!alreadyThere) {
        CleanupAction ruleAction;
        ruleAction.message = message;
        ruleAction.reason = CleanupReason::Rule;
        ruleAction.ruleName = rule.name;
        ruleAction.ruleAction = action;
        ruleAction.ruleFolder = rule.folder;
        chosen = ruleAction;
      }
      if (rule.stopProcessing) {
        break;
      }
    }
    if (chosen) {
      actions.push_back(*chosen);
    }
  }
  return actions;
}

std::vector<CleanupAction> giveRulesPriority(const std::vector<CleanupAction>& ruleActions,
                                             const std::vector<CleanupAction>& otherActions) {
  std::set<std::pair<std::string, std::string>> takenByRules;
  for (const auto& action : ruleActions) {
    takenByRules.emplace(action.message.accountName, action.message.identifier);
  }
  std::vector<CleanupAction> combined = ruleActions;
  for (const auto& action : otherActions) {
    if (takenByRules.count({action.message.accountName, action.message.identifier}) == 0) {
      combined.push_back(action);
    }
  }
  return combined;
}

}  // namespace email_cleaner
