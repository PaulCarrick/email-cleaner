#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "email_cleaner/email_message.hpp"

namespace email_cleaner {

// Everything needed to put one moved message back where it came from.
struct MoveRecord {
  std::string recordIdentifier;
  std::string runIdentifier;
  std::string movedAt;
  std::string reason;
  std::string internetMessageIdentifier;
  std::string subject;
  std::string senderAddress;
  std::string receivedAt;
  std::string sourceAccount;
  std::string sourceFolderIdentifier;
  std::string sourceFolderPath;
  std::string sourceMessageIdentifier;
  std::string destinationAccount;
  std::string destinationFolderIdentifier;
  std::string destinationMessageIdentifier;
  // For moves between accounts: where the original went in the source account (its deleted items).
  std::string originalParkedFolderIdentifier;
  std::string originalParkedMessageIdentifier;
};

struct RunSummary {
  std::string runIdentifier;
  std::size_t movedCount = 0;
  std::size_t restoredCount = 0;
};

// Append-only JSON Lines log of moves and restores. Each line is one event, so a crash
// never loses earlier entries.
class MoveJournal {
public:
  explicit MoveJournal(std::filesystem::path journalPath);

  void recordMove(const MoveRecord& record);
  void recordRestore(const std::string& recordIdentifier);

  // Returns moves that have not been restored yet, oldest first, optionally limited to one run.
  std::vector<MoveRecord> pendingMoves(const std::string& runIdentifier) const;

  // One summary per run, newest first.
  std::vector<RunSummary> summarizeRuns() const;

private:
  void appendLine(const std::string& line);

  std::filesystem::path journalPath;
};

}  // namespace email_cleaner
