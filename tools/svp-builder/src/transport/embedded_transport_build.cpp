#include "svp/builder/embedded_svpi_transport.hpp"

#include "build_interrupt.hpp"
#include "embed_step_journal.hpp"
#include "embedding_interrupt.hpp"
#include "engine/build_journal_session.hpp"

#include "svp/exec/cancellation_token.hpp"
#include "svp/exec/journal_error.hpp"
#include "svp/exec/journal_layout.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace svp::builder {

namespace {

// The SVPI an embedded build embeds lives beside the output, in
// `<output>-embedding/`, not in the temporary directory, with the journal of
// the build that writes it: a resumed build resumes that SVPI build, or embeds
// the SVPI it finished. The name inside is the SVPI's own provenance name for
// it.
constexpr std::string_view kEmbeddingDirectorySuffix = "-embedding";
constexpr std::string_view kEmbeddedSvpiFileName = "semantic-package.svpi";

std::filesystem::path embedding_directory(const std::filesystem::path& output_path) {
  std::filesystem::path directory = output_path;
  directory += kEmbeddingDirectorySuffix;
  return directory;
}

}  // namespace

EmbeddedTransportBuildResult build_embedded_svpi_transport(
    const EmbeddedTransportBuildOptions& options) {
  EmbeddedTransportBuildResult result;
  result.output_path = options.output_path;

  // While this build runs, Ctrl-C or SIGTERM cancels it (build_interrupt.hpp)
  // rather than ending the process at once; a cancel that lands while or
  // after the SVPI is built stops the build before the embedding
  // (embedding_interrupt.hpp).
  svp::exec::CancellationToken cancellation;
  const BuildInterruptScope interrupt_scope(cancellation);

  const std::filesystem::path work_directory = embedding_directory(options.output_path);
  const std::filesystem::path svpi_path = work_directory / kEmbeddedSvpiFileName;
  auto create_options = options.svpi_options;
  const bool resuming = create_options.journal_mode == RecoveryJournalMode::resume;

  std::error_code error;
  if (!resuming && std::filesystem::exists(options.output_path, error) &&
      !options.overwrite_output) {
    result.error_message = "output already exists; pass --overwrite to replace it";
    return result;
  }

  // The build's journal is held from here until the output is written, so
  // no other build of this output starts meanwhile (embed_step_journal.hpp).
  std::optional<detail::EmbedStepJournal> journal;
  try {
    journal.emplace(resuming ? detail::EmbedStepJournal::resume(options.output_path)
                             : detail::EmbedStepJournal::begin(options.output_path,
                                                               create_options.journal_mode));
  } catch (const engine::RecoveryJournalBlocked& blocked) {
    result.error_message = blocked.what();
    result.pipeline_failure = BuildPipelineFailure::recovery_journal;
    return result;
  } catch (const svp::exec::JournalError& journal_error) {
    result.error_message =
        std::string("cannot create the recovery journal: ") + journal_error.what();
    return result;
  }
  if (!resuming) {
    // A new build starts from nothing; this build now owns the folder.
    std::filesystem::remove_all(work_directory, error);
  }

  // The SVPI build journals beside the SVPI it writes and deletes that
  // journal once the SVPI passes strict validation, so a resumed build whose
  // SVPI is there with no journal beside it has only the embedding left.
  const bool svpi_built =
      resuming && !std::filesystem::exists(svp::exec::journal_layout_for(svpi_path).root, error) &&
      std::filesystem::exists(svpi_path, error);
  if (!svpi_built) {
    create_options.output_path = svpi_path.string();
    create_options.journal_mode =
        resuming && std::filesystem::exists(svp::exec::journal_layout_for(svpi_path).root, error)
            ? RecoveryJournalMode::resume
            : RecoveryJournalMode::require_new;
    const auto svpi = interlace_create(create_options);
    if (!svpi.success) {
      result.error_message = "Canonical SVPI build failed: " + svpi.error_message;
      result.pipeline_failure = svpi.pipeline_failure;
      result.pipeline_exit_code = svpi.pipeline_exit_code;
      if (svpi.pipeline_failure == BuildPipelineFailure::cancelled) {
        journal->keep_interrupted();
      } else {
        journal->keep_failed();
      }
      return result;
    }
  }
  if (detail::stop_before_embedding(cancellation, *journal, result)) {
    return result;
  }

  EmbeddedTransportEmbedOptions embed;
  embed.container_path = create_options.source_path;
  embed.svpi_path = svpi_path;
  embed.output_path = options.output_path;
  embed.ffprobe_path = create_options.ffprobe_path;
  // A resumed build continues one that checked the output when it started,
  // and replaces any output its interrupted embedding wrote.
  embed.overwrite_output = options.overwrite_output || resuming;
  embed.progress_sink = create_options.progress_sink;
  const auto embedded = embed_svpi_transport(embed);
  result.validation_report = embedded.validation_report;
  if (!embedded.success) {
    journal->keep_failed();
    result.error_message = "Embedded SVPI Transport build failed: " + embedded.error_message +
                           "; the recovery journal is kept at " +
                           svp::exec::journal_layout_for(options.output_path).root.string() +
                           " for --resume";
    return result;
  }

  // The journal goes last, so the build holds its lock until nothing of it
  // is left.
  std::filesystem::remove_all(work_directory, error);
  journal->finish();
  result.success = true;
  return result;
}

}  // namespace svp::builder
