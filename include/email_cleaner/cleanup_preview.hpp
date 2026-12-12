#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "email_cleaner/email_message.hpp"
#include "email_cleaner/settings.hpp"

namespace email_cleaner {

// One row of a preview: a group of duplicates or one old verification-code email, with the
// indexes of the actions (into the list it was built from) that moving it would carry out.
struct PreviewEntry {
  std::string kind;  // "duplicate" or "verificationCode"
  nlohmann::json details;
  std::vector<std::size_t> actionIndexes;
  // Identity keys of the emails in the entry (for duplicates, the kept one first), for ignoring it.
  std::vector<std::string> messageKeys;
};

std::vector<PreviewEntry> buildPreviewEntries(const std::vector<CleanupAction>& actions,
                                              const std::vector<EmailMessage>& messages, const Settings& settings);

// What a preview shows: each group of duplicates (the accounts involved, the first lines of the
// body, and the sender and subject of every copy, marking the one that is kept) and the old
// verification-code emails. Messages are matched to accounts by name; addresses come from settings.
nlohmann::json buildPreview(const std::vector<CleanupAction>& actions, const std::vector<EmailMessage>& messages,
                            const Settings& settings);

// The first non-empty lines of a body, trimmed and shortened, for showing what a message says.
std::vector<std::string> firstBodyLines(const std::string& bodyText, std::size_t lineCount);

// Saves and loads the actions of a preview, so the reviewed list can be moved without scanning
// again. The plan holds only what moving needs, not the message bodies.
void savePreviewPlan(const std::filesystem::path& planPath, const std::vector<CleanupAction>& actions);
std::vector<CleanupAction> loadPreviewPlan(const std::filesystem::path& planPath);

// Where the preview plan is kept: next to the move log.
std::filesystem::path previewPlanPath(const Settings& settings);

}  // namespace email_cleaner
