#pragma once

#include <filesystem>
#include <set>
#include <string>
#include <vector>

#include "email_cleaner/email_message.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// A message's identity that survives rescans and moves within an account: the account and the
// Message-ID header, or, when there is none, the account, folder, received time and subject.
std::string messageIdentityKey(const EmailMessage& message);

// Matches the user chose to ignore, kept in ignored-matches.json next to the move log. An ignored
// duplicate group is never a match again for those emails; an ignored verification code is
// never moved.
class IgnoreList {
public:
  explicit IgnoreList(std::filesystem::path filePath);

  // keys: the identity keys of the emails in the match (for duplicates, the kept one first).
  void ignore(const std::string& kind, const std::vector<std::string>& keys);
  void stopIgnoring(const std::string& kind, const std::vector<std::string>& keys);

  bool isIgnoredPair(const std::string& firstKey, const std::string& secondKey) const;
  bool isIgnoredCode(const std::string& key) const;
  // A rule match is ignored by rule name and email, so other rules still apply to that email.
  bool isIgnoredRuleMatch(const std::string& ruleName, const std::string& key) const;

  // Drops actions the user ignored: duplicates whose copy and kept email are in one ignored
  // group, and ignored verification codes. messages supplies the kept emails.
  std::vector<CleanupAction> removeIgnored(const std::vector<CleanupAction>& actions,
                                           const std::vector<EmailMessage>& messages) const;

private:
  void save() const;

  std::filesystem::path filePath;
  std::vector<std::set<std::string>> ignoredGroups;
  std::set<std::string> ignoredCodes;
  std::set<std::string> ignoredRuleMatches;
};

// Where the ignore list is kept: next to the move log.
std::filesystem::path ignoreListPath(const Settings& settings);

}  // namespace email_cleaner
