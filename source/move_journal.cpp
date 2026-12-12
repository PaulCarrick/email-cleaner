#include "email_cleaner/move_journal.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

namespace email_cleaner {

namespace {

nlohmann::json toJson(const MoveRecord& record) {
  return {
    {"event", "move"},
    {"recordIdentifier", record.recordIdentifier},
    {"runIdentifier", record.runIdentifier},
    {"movedAt", record.movedAt},
    {"reason", record.reason},
    {"internetMessageIdentifier", record.internetMessageIdentifier},
    {"subject", record.subject},
    {"senderAddress", record.senderAddress},
    {"receivedAt", record.receivedAt},
    {"sourceAccount", record.sourceAccount},
    {"sourceFolderIdentifier", record.sourceFolderIdentifier},
    {"sourceFolderPath", record.sourceFolderPath},
    {"sourceMessageIdentifier", record.sourceMessageIdentifier},
    {"destinationAccount", record.destinationAccount},
    {"destinationFolderIdentifier", record.destinationFolderIdentifier},
    {"destinationMessageIdentifier", record.destinationMessageIdentifier},
    {"originalParkedFolderIdentifier", record.originalParkedFolderIdentifier},
    {"originalParkedMessageIdentifier", record.originalParkedMessageIdentifier},
  };
}

MoveRecord fromJson(const nlohmann::json& document) {
  MoveRecord record;
  const auto text = [&](const char* key) { return document.value(key, std::string()); };
  record.recordIdentifier = text("recordIdentifier");
  record.runIdentifier = text("runIdentifier");
  record.movedAt = text("movedAt");
  record.reason = text("reason");
  record.internetMessageIdentifier = text("internetMessageIdentifier");
  record.subject = text("subject");
  record.senderAddress = text("senderAddress");
  record.receivedAt = text("receivedAt");
  record.sourceAccount = text("sourceAccount");
  record.sourceFolderIdentifier = text("sourceFolderIdentifier");
  record.sourceFolderPath = text("sourceFolderPath");
  record.sourceMessageIdentifier = text("sourceMessageIdentifier");
  record.destinationAccount = text("destinationAccount");
  record.destinationFolderIdentifier = text("destinationFolderIdentifier");
  record.destinationMessageIdentifier = text("destinationMessageIdentifier");
  record.originalParkedFolderIdentifier = text("originalParkedFolderIdentifier");
  record.originalParkedMessageIdentifier = text("originalParkedMessageIdentifier");
  return record;
}

}  // namespace

MoveJournal::MoveJournal(std::filesystem::path journalPath) : journalPath(std::move(journalPath)) {}

void MoveJournal::appendLine(const std::string& line) {
  if (journalPath.has_parent_path()) {
    std::filesystem::create_directories(journalPath.parent_path());
  }
  std::ofstream stream(journalPath, std::ios::app);
  if (!stream) {
    throw std::runtime_error("Cannot write the move log " + journalPath.string());
  }
  stream << line << '\n';
  stream.flush();
  if (!stream) {
    throw std::runtime_error("Cannot write the move log " + journalPath.string());
  }
}

void MoveJournal::recordMove(const MoveRecord& record) {
  appendLine(toJson(record).dump());
}

void MoveJournal::recordRestore(const std::string& recordIdentifier) {
  appendLine(nlohmann::json{{"event", "restore"}, {"recordIdentifier", recordIdentifier}}.dump());
}

std::vector<MoveRecord> MoveJournal::pendingMoves(const std::string& runIdentifier) const {
  std::ifstream stream(journalPath);
  std::vector<MoveRecord> moves;
  std::set<std::string> restoredRecords;
  std::string line;
  while (std::getline(stream, line)) {
    if (line.empty()) {
      continue;
    }
    const auto document = nlohmann::json::parse(line, nullptr, false);
    if (!document.is_object()) {
      continue;
    }
    const std::string event = document.value("event", std::string());
    if (event == "move") {
      moves.push_back(fromJson(document));
    } else if (event == "restore") {
      restoredRecords.insert(document.value("recordIdentifier", std::string()));
    }
  }
  std::vector<MoveRecord> pending;
  for (auto& move : moves) {
    if (restoredRecords.count(move.recordIdentifier) == 0 &&
        (runIdentifier.empty() || move.runIdentifier == runIdentifier)) {
      pending.push_back(std::move(move));
    }
  }
  return pending;
}

}  // namespace email_cleaner

namespace email_cleaner {

std::vector<RunSummary> MoveJournal::summarizeRuns() const {
  std::ifstream stream(journalPath);
  std::vector<RunSummary> runs;
  std::map<std::string, std::size_t> runIndexByIdentifier;
  std::map<std::string, std::string> runByRecord;
  std::string line;
  while (std::getline(stream, line)) {
    const auto document = nlohmann::json::parse(line, nullptr, false);
    if (!document.is_object()) {
      continue;
    }
    const std::string event = document.value("event", std::string());
    const std::string recordIdentifier = document.value("recordIdentifier", std::string());
    if (event == "move") {
      const std::string runIdentifier = document.value("runIdentifier", std::string());
      auto [iterator, inserted] = runIndexByIdentifier.emplace(runIdentifier, runs.size());
      if (inserted) {
        runs.push_back(RunSummary{runIdentifier, 0, 0});
      }
      ++runs[iterator->second].movedCount;
      runByRecord[recordIdentifier] = runIdentifier;
    } else if (event == "restore") {
      const auto run = runByRecord.find(recordIdentifier);
      if (run != runByRecord.end()) {
        ++runs[runIndexByIdentifier.at(run->second)].restoredCount;
      }
    }
  }
  std::reverse(runs.begin(), runs.end());
  return runs;
}

}  // namespace email_cleaner
