#pragma once

#include <chrono>
#include <vector>

#include "email_cleaner/email_message.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

RuleActionType parseRuleAction(const std::string& text);
std::string describeRuleAction(RuleActionType action);

// Applies the enabled rules, top to bottom, to scanned emails.
class RuleEngine {
public:
  RuleEngine(std::vector<MailRule> rules, std::chrono::sys_seconds currentTime);

  bool matches(const MailRule& rule, const EmailMessage& message) const;

  // One action per email that a rule acts on: the first matching rule, then later ones only if
  // it does not stop processing (the last match wins, since an email can only be moved once).
  // Emails already in the rule's destination folder are left alone.
  std::vector<CleanupAction> apply(const std::vector<EmailMessage>& messages) const;

private:
  std::vector<MailRule> rules;
  std::chrono::sys_seconds currentTime;
};

// Combines rule actions with duplicate and verification-code actions; a rule wins over the others.
std::vector<CleanupAction> giveRulesPriority(const std::vector<CleanupAction>& ruleActions,
                                             const std::vector<CleanupAction>& otherActions);

}  // namespace email_cleaner
