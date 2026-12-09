#include "embed_step_journal.hpp"

#include "engine/build_journal_session.hpp"

#include "svp/core/version.hpp"
#include "svp/exec/journal_error.hpp"
#include "svp/exec/journal_layout.hpp"
#include "svp/exec/journal_records.hpp"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace svp::builder::detail {
namespace {

std::string utc_now() {
  const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
  std::ostringstream out;
  out << std::put_time(std::gmtime(&now), "%Y-%m-%dT%H:%M:%SZ");
  return out.str();
}

bool records_only_the_embed_step(const svp::exec::RecoveryJournal& journal) {
  const std::vector<std::pair<std::string, std::string>> tasks = journal.recorded_tasks();
  return tasks.size() == 1 && tasks.front().first == kEmbedStepTaskId &&
         tasks.front().second == kEmbedStepTaskType;
}

}  // namespace

EmbedStepJournal::EmbedStepJournal(svp::exec::RecoveryJournal journal)
    : journal_(std::move(journal)) {}

EmbedStepJournal EmbedStepJournal::begin(const std::filesystem::path& output_path,
                                         RecoveryJournalMode mode) {
  // require_new refuses an existing journal; fresh deletes one no build holds.
  engine::BuildJournalSession new_journal(mode, output_path);
  const svp::exec::BuildSessionRecord session{
      .id = new_journal.prepare(),
      .started_utc = utc_now(),
      .svp_version = svp::core::spec_version_label(),
      .builder_version = svp::core::tool_version_label("svp-builder"),
      .status = svp::exec::BuildSessionStatus::active};
  // Outputs get their missing parent directories created (output path
  // policy); the journal beside the output follows the same rule.
  const std::filesystem::path parent =
      svp::exec::journal_layout_for(output_path).root.parent_path();
  std::error_code parent_error;
  if (!parent.empty()) {
    std::filesystem::create_directories(parent, parent_error);
  }
  // The SVPI build records and checks the source in its own journal; the
  // embedding checks the SVPI's media binding against the source again.
  svp::exec::RecoveryJournal journal =
      svp::exec::RecoveryJournal::create(output_path, session, {});
  journal.record_task(svp::exec::JournalTaskRecord{.task_id = std::string(kEmbedStepTaskId),
                                                   .task_type = std::string(kEmbedStepTaskType),
                                                   .cache_key = std::nullopt,
                                                   .depends_on = {}});
  return EmbedStepJournal(std::move(journal));
}

EmbedStepJournal EmbedStepJournal::resume(const std::filesystem::path& output_path) {
  const std::filesystem::path root = svp::exec::journal_layout_for(output_path).root;
  std::error_code error;
  if (!std::filesystem::exists(root, error)) {
    throw engine::RecoveryJournalBlocked("--resume: there is no recovery journal at " +
                                         root.string() +
                                         " to resume; run without --resume to start a new build");
  }
  std::optional<svp::exec::RecoveryJournal> journal;
  try {
    journal.emplace(svp::exec::RecoveryJournal::open(output_path));
  } catch (const svp::exec::JournalError& journal_error) {
    throw engine::RecoveryJournalBlocked("--resume: cannot open the recovery journal at " +
                                         root.string() + ": " + journal_error.what());
  }
  if (!records_only_the_embed_step(*journal)) {
    throw engine::RecoveryJournalBlocked(
        "--resume: the recovery journal at " + root.string() +
        " is not an embedded SVPI build's; pass --fresh to discard it and start over");
  }
  return EmbedStepJournal(std::move(*journal));
}

void EmbedStepJournal::finish() {
  journal_.finish_success(svp::exec::JournalRetention::delete_on_success);
}

void EmbedStepJournal::keep_failed() {
  journal_.set_build_session_status(journal_.build_session_id(),
                                    svp::exec::BuildSessionStatus::failed);
  journal_.close();
}

void EmbedStepJournal::keep_interrupted() {
  journal_.set_build_session_status(journal_.build_session_id(),
                                    svp::exec::BuildSessionStatus::interrupted);
  journal_.close();
}

}  // namespace svp::builder::detail
