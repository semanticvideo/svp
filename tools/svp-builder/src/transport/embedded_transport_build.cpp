#include "svp/builder/embedded_svpi_transport.hpp"

#include "build_interrupt.hpp"
#include "embed_step_journal.hpp"
#include "embedding_interrupt.hpp"
#include "engine/build_journal_session.hpp"
#include "validation_error_text.hpp"

#include "svp/exec/cancellation_token.hpp"
#include "svp/exec/journal_error.hpp"
#include "svp/exec/journal_layout.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace svp::builder {

namespace {

// The SVPI basename is also its name in the embedded payload's provenance.
constexpr std::string_view kEmbeddedSvpiFileName = "semantic-package.svpi";

class EmbeddedSidecarProgressSink final : public BuildProgressSink {
 public:
  explicit EmbeddedSidecarProgressSink(std::shared_ptr<BuildProgressSink> sink)
      : sink_(std::move(sink)) {}

  void emit(const ProgressEvent& event) override {
    if (event.kind != ProgressEventKind::artifact_written ||
        event.stage_id != ProgressStageId::svpi_write) {
      sink_->emit(event);
    }
  }

 private:
  std::shared_ptr<BuildProgressSink> sink_;
};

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
  } catch (const std::filesystem::filesystem_error& filesystem_error) {
    result.error_message = filesystem_error.what();
    return result;
  }

  const std::filesystem::path svpi_path = journal->work_directory() / kEmbeddedSvpiFileName;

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
    // The SVPI is a journal file consumed by embedding, not a public output.
    create_options.progress_sink = std::make_shared<EmbeddedSidecarProgressSink>(
        create_options.progress_sink ? create_options.progress_sink : default_progress_sink());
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
  embed.progress_sink = options.svpi_options.progress_sink;
  const auto embedded = embed_svpi_transport(embed);
  result.validation_report = embedded.validation_report;
  if (!embedded.success) {
    journal->keep_failed();
    result.error_message = "Embedded SVPI Transport build failed: " + embedded.error_message +
                           "; the recovery journal is kept at " +
                           svp::exec::journal_layout_for(options.output_path).root.string() +
                           " for --resume" +
                           validation_errors_text(result.validation_report.errors);
    return result;
  }

  try {
    journal->finish();
  } catch (const std::filesystem::filesystem_error& filesystem_error) {
    journal->keep_failed();
    result.error_message = filesystem_error.what();
    return result;
  }
  result.success = true;
  return result;
}

}  // namespace svp::builder
