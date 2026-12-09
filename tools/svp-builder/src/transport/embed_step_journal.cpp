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
#include <system_error>
#include <utility>
#include <vector>

namespace svp::builder::detail {
namespace {

namespace fs = std::filesystem;

// The inner SVPI and its journal stay beside the output for --resume.
constexpr std::string_view kEmbeddingDirectorySuffix = "-embedding";

fs::path embedding_directory(fs::path output_path) {
  output_path += kEmbeddingDirectorySuffix;
  return output_path;
}

fs::file_type entry_type(const fs::path& path) {
  // A dangling symlink is still an existing entry and must be protected.
  std::error_code error;
  const auto status = fs::symlink_status(path, error);
  if (error && error != std::errc::no_such_file_or_directory) {
    throw fs::filesystem_error("inspect build path", path, error);
  }
  return status.type();
}

bool journal_directory_exists(const fs::path& root) {
  const auto type = entry_type(root);
  if (type == fs::file_type::not_found) {
    return false;
  }
  if (type != fs::file_type::directory) {
    throw engine::RecoveryJournalBlocked("recovery journal path is not a directory: " +
                                         root.string());
  }
  return true;
}

[[noreturn]] void refuse_unowned_directory(const fs::path& directory) {
  throw engine::RecoveryJournalBlocked(
      "embedding work path already exists without a matching build journal: " +
      directory.string() + "; move it aside or choose a different output");
}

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

EmbedStepJournal::EmbedStepJournal(svp::exec::RecoveryJournal journal,
                                   fs::path work_directory)
    : journal_(std::move(journal)), work_directory_(std::move(work_directory)) {}

EmbedStepJournal EmbedStepJournal::begin(const std::filesystem::path& output_path,
                                         RecoveryJournalMode mode) {
  fs::path work_directory = embedding_directory(output_path);
  const fs::path root = svp::exec::journal_layout_for(output_path).root;
  if (mode == RecoveryJournalMode::fresh && journal_directory_exists(root)) {
    auto previous = svp::exec::RecoveryJournal::open(output_path);
    if (const auto type = entry_type(work_directory); type != fs::file_type::not_found) {
      if (type != fs::file_type::directory || !records_only_the_embed_step(previous)) {
        refuse_unowned_directory(work_directory);
      }
      // Remove the old workspace while its journal still holds the lock.
      fs::remove_all(work_directory);
    }
    previous.finish_success(svp::exec::JournalRetention::delete_on_success);
  }

  engine::BuildJournalSession new_journal(RecoveryJournalMode::require_new, output_path);
  const std::string session_id = new_journal.prepare();
  if (entry_type(work_directory) != fs::file_type::not_found) {
    refuse_unowned_directory(work_directory);
  }

  const svp::exec::BuildSessionRecord session{
      .id = session_id,
      .started_utc = utc_now(),
      .svp_version = svp::core::spec_version_label(),
      .builder_version = svp::core::tool_version_label("svp-builder"),
      .status = svp::exec::BuildSessionStatus::active};
  // Outputs get their missing parent directories created (output path
  // policy); the journal beside the output follows the same rule.
  const std::filesystem::path parent = root.parent_path();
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
  // Create the workspace only after the locked journal records its owner.
  std::error_code work_error;
  if (!fs::create_directory(work_directory, work_error)) {
    journal.finish_success(svp::exec::JournalRetention::delete_on_success);
    if (work_error && work_error != std::errc::file_exists) {
      throw fs::filesystem_error("create embedding work directory", work_directory, work_error);
    }
    refuse_unowned_directory(work_directory);
  }
  return EmbedStepJournal(std::move(journal), std::move(work_directory));
}

EmbedStepJournal EmbedStepJournal::resume(const std::filesystem::path& output_path) {
  const std::filesystem::path root = svp::exec::journal_layout_for(output_path).root;
  if (!journal_directory_exists(root)) {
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
        " is not an embedded SVPI build's");
  }
  fs::path work_directory = embedding_directory(output_path);
  const auto type = entry_type(work_directory);
  if (type == fs::file_type::not_found) {
    if (!fs::create_directory(work_directory)) {
      refuse_unowned_directory(work_directory);
    }
  } else if (type != fs::file_type::directory) {
    throw engine::RecoveryJournalBlocked(
        "--resume: embedding work path is not a directory: " + work_directory.string());
  }
  return EmbedStepJournal(std::move(*journal), std::move(work_directory));
}

void EmbedStepJournal::finish() {
  // If cleanup fails or is interrupted, the owner journal is still present.
  fs::remove_all(work_directory_);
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
