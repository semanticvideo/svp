#pragma once

#include "svp/builder/build_progress.hpp"
#include "svp/builder/build_pipeline.hpp"
#include "svp/package/media_binding.hpp"
#include "svp/package/media_binding_factory.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace svp::builder {

class BuildParticipation;

struct InterlaceCreateOptions {
  std::string source_path;
  // Where capture metadata is read (BuildPipelineOptions::capture_source_path),
  // or what it is (BuildPipelineOptions::capture).
  std::string capture_source_path;
  std::optional<svp::media::CaptureMetadata> capture;
  std::string output_path;
  std::string staging_dir;
  std::string model_cache_dir;
  std::string ffprobe_path = "ffprobe";
  std::string ffmpeg_path = "ffmpeg";
  std::string probe_json_path;
  std::string sherpa_lib_path;
  svp::vision::InferencePerformanceOptions performance;
  std::string visual_tracking_quality{
      svp::vision::kDefaultVisualTrackingQualityName};
  CapabilitySwitches capability_switches;
  bool compute_full_blake3 = true;
  bool compute_chunk_proof = true;
  bool core_only_diagnostic = false;
  bool allow_fallback_diarization = false;
  bool force_single_speaker = false;
  bool serial_pipeline = false;
  // The recovery journal lives next to the output it belongs to
  // (`<output>-journal/`, for example `clip.svpi-journal/`).
  RecoveryJournalMode journal_mode = RecoveryJournalMode::require_new;
  // --quiet: the package build prints no per-stage summaries on standard
  // error, exactly as an .svp build (BuildPipelineOptions::quiet).
  bool quiet = false;
  std::shared_ptr<BuildProgressSink> progress_sink;
  std::shared_ptr<BuildParticipation> participation;
  // --distributed: the paired workers the package build may use
  // (distributed_execution.hpp), exactly as for an .svp build. Null builds
  // on this Mac alone.
  std::shared_ptr<DistributedExecution> distributed;
  // Runtime thread counts to use as given (BuildPipelineOptions::thread_plan:
  // a whole-video job builds with the batch Mac's plan). Empty: resolved from
  // this host, as always.
  std::optional<svp::models::ThreadPlan> thread_plan;
  // BuildPipelineOptions::embedding_generator: a test seam no command-line
  // route sets.
  EmbeddingGenerator embedding_generator;
  // BuildPipelineOptions::draft_verdict: a test seam no command-line route
  // sets.
  DraftPublicationVerdict draft_verdict;
};

struct InterlaceCreateResult {
  // The SVPI was written and passed strict validation.
  bool success = false;
  std::filesystem::path svpi_path;
  std::string error_message;
  std::string blake3_state;
  std::string binding_state;
  // The written SVPI passed strict validation.
  bool validator_passed = false;
  // The errors a refused SVPI failed strict validation with: its own, or
  // those of the package draft its sections come from.
  std::vector<svp::validation::ValidationFinding> validation_errors;
  // The runtime thread plan the package build ran with.
  std::optional<svp::models::ThreadPlanResolution> thread_plan;
  // Why the package build did not complete, when it did not.
  BuildPipelineFailure pipeline_failure = BuildPipelineFailure::none;
  // Process exit status the failure calls for (0 when none does).
  int pipeline_exit_code = 0;
};

[[nodiscard]] InterlaceCreateResult interlace_create(
    const InterlaceCreateOptions& options);

struct InterlaceValidateOptions {
  std::string svpi_path;
  std::string media_path;
  std::string ffprobe_path = "ffprobe";
  std::string validation_codes_path;
  std::shared_ptr<BuildProgressSink> progress_sink;
};

struct InterlaceValidateResult {
  bool structure_valid = false;
  bool binding_verified = false;
  bool binding_attempted = false;
  std::string binding_state_label;
  std::vector<std::string> binding_passing_checks;
  std::vector<std::string> binding_failing_checks;
  svp::validation::ValidationReport validation_report;
  std::string error_message;
};

[[nodiscard]] InterlaceValidateResult interlace_validate(
    const InterlaceValidateOptions& options);

struct InterlaceInspectOptions {
  std::string svpi_path;
};

struct InterlaceInspectResult {
  bool success = false;
  std::string error_message;
  std::string artifact_type;
  std::string svpi_version;
  std::string manifest_format;
  std::string binding_id;
  std::string binding_contract;
  std::string binding_verification_state;
  std::string blake3_state;
  std::string blake3_hash;
  std::string media_id;
  std::string size_bytes;
  std::string duration_us;
  std::string container_format;
  std::string original_filename_hint;
  bool has_media_original = false;
  bool has_index_sqlite = false;
  bool has_index_manifest = false;
  bool has_provenance = false;
  std::vector<std::string> section_states;
  std::vector<std::string> root_entries;
  std::uint64_t entry_count = 0;
  bool recombination_ready = false;
};

[[nodiscard]] InterlaceInspectResult interlace_inspect(
    const InterlaceInspectOptions& options);

struct InterlaceExtractOptions {
  std::string svp_path;
  std::string out_dir;
  std::string validation_codes_path;
  std::string ffprobe_path = "ffprobe";
  std::shared_ptr<BuildProgressSink> progress_sink;
};

struct InterlaceExtractResult {
  bool success = false;
  std::filesystem::path extracted_media_path;
  std::filesystem::path extracted_svpi_path;
  std::string error_message;
  std::string media_filename;
};

[[nodiscard]] InterlaceExtractResult interlace_extract(
    const InterlaceExtractOptions& options);

struct InterlaceRecombineOptions {
  std::string media_path;
  std::string svpi_path;
  std::string output_path;
  std::string staging_dir;
  std::string ffprobe_path = "ffprobe";
  std::string validation_codes_path;
  std::shared_ptr<BuildProgressSink> progress_sink;
};

struct InterlaceRecombineResult {
  bool success = false;
  std::filesystem::path svp_path;
  bool binding_verified = false;
  std::string binding_state_label;
  std::vector<std::string> binding_passing_checks;
  std::vector<std::string> binding_failing_checks;
  svp::validation::ValidationReport validation_report;
  std::string error_message;
};

[[nodiscard]] InterlaceRecombineResult interlace_recombine(
    const InterlaceRecombineOptions& options);

}  // namespace svp::builder
