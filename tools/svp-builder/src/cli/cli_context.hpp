#pragma once

#include "cli_runtime_tools.hpp"
#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/runtime_tools.hpp"

#include <CLI/CLI.hpp>

#if defined(__APPLE__)
#include "workers/workers_cli.hpp"
#endif

#include <optional>
#include <string>
#include <vector>

namespace svp::builder {
class BuildProgressSink;
struct InterlaceValidateResult;
struct InterlaceInspectResult;
struct BatchCreateResult;
struct ScanResult;
struct BatchValidateResult;
struct CompleteIdentityBatchResult;
}

// Diarization commands run outside a build, so they use the sherpa entry of
// this host's local thread plan (OCR does not run in them).
inline svp::models::SherpaThreadCounts local_sherpa_threads() {
  return svp::models::resolve_local_thread_plan(
             svp::models::detect_host_cpu_topology(),
             /*ocr_recognition_workers=*/1)
      .sherpa;
}

struct ProbeCliOptions {
  std::string source_path;
  std::string probe_json_path;
  std::string ffprobe_path = "ffprobe";
  bool json_output = false;
};

struct DiarizeCliOptions {
  std::string wav_path;
  std::string model_dir;
  std::string sherpa_lib_path;
  std::string segments_jsonl_path;
};

struct DiarizeReplayCliOptions {
  std::string staging_dir;
  std::string model_dir;
  std::string sherpa_lib_path;
  std::string out_words_jsonl_path;
  bool microphone_reconciliation = false;
  bool skip_fingerprints = false;
};

// --resume / --fresh as a journal mode; neither is RecoveryJournalMode::
// require_new (an existing journal stops the build with instructions).
inline svp::builder::RecoveryJournalMode journal_mode_from_flags(bool resume, bool fresh) {
  if (resume) return svp::builder::RecoveryJournalMode::resume;
  if (fresh) return svp::builder::RecoveryJournalMode::fresh;
  return svp::builder::RecoveryJournalMode::require_new;
}

struct BuildCliOptions {
  std::string source_path;
  std::string probe_json_path;
  std::string ffprobe_path = "ffprobe";
  std::string ffmpeg_path = "ffmpeg";
  std::string output_path;
  std::string output_format = "svp";
  std::string staging_dir;
  std::string model_cache_dir;
  std::string stop_after = "package";
  svp::vision::InferencePerformanceOptions performance;
  std::string visual_tracking_quality{
      svp::vision::kDefaultVisualTrackingQualityName};
  svp::builder::CapabilitySwitches capability_switches;
  std::string sherpa_lib_path;
  bool allow_fallback_diarization = false;
  bool force_single_speaker = false;
  bool serial_pipeline = false;
  // --max-resolution (resize/resized_source.hpp).
  std::optional<int> max_resolution;
  // --coordinators (batch/video_placement.hpp): other Macs that may coordinate
  // this video while this Mac coordinates another, or `all`.
  std::vector<std::string> coordinators;
  // --resume / --fresh (RC2 §21), mutually exclusive.
  bool resume = false;
  bool fresh = false;
  // --distributed: OCR frame batches may also run on paired workers.
  // --require-workers N (implies --distributed): fail unless N are ready.
  // --max-workers N: a distributed build supplies and uses at most N; unset,
  // SVP_MAX_WORKERS decides (resolve_max_workers).
  bool distributed = false;
  std::size_t require_workers = 0;
  std::optional<std::size_t> max_workers;
  std::string progress_mode = "auto";
  std::string run_report_path;
  bool quiet = false;
  bool verbose = false;
  bool overwrite = false;
  // Filled by apply_cli_runtime_tools() after parsing.
  std::optional<svp::builder::RuntimeToolSelection> runtime_tools;
  // Not a command-line option: set only by the builder test host
  // (BuildPipelineOptions::embedding_generator). Empty in svp-builder.
  svp::builder::EmbeddingGenerator embedding_generator;
  // Not a command-line option: set only by the builder test host
  // (BuildPipelineOptions::draft_verdict). Empty in svp-builder.
  svp::builder::DraftPublicationVerdict draft_verdict;
};

// `svp-builder build-batch` (M6, batch/build_batch.hpp): many videos, each
// built as `build` builds one, spread over this Mac and --coordinators.
struct BuildBatchCliOptions {
  std::vector<std::string> sources;
  std::string out_dir;
  std::string output_format = "svp";
  std::string ffprobe_path = "ffprobe";
  std::string ffmpeg_path = "ffmpeg";
  std::string staging_dir;
  std::string model_cache_dir;
  svp::vision::InferencePerformanceOptions performance;
  std::string visual_tracking_quality{
      svp::vision::kDefaultVisualTrackingQualityName};
  svp::builder::CapabilitySwitches capability_switches;
  std::string sherpa_lib_path;
  bool allow_fallback_diarization = false;
  bool force_single_speaker = false;
  bool serial_pipeline = false;
  // Batch level: --resume keeps complete, verified outputs; --fresh and
  // --overwrite build every video again.
  bool resume = false;
  bool fresh = false;
  bool overwrite = false;
  bool distributed = false;
  std::size_t require_workers = 0;
  std::optional<std::size_t> max_workers;
  std::vector<std::string> coordinators;
  // One run report per video, beside its output (<output>.run-report.json).
  bool run_report = false;
  std::string progress_mode = "auto";
  bool quiet = false;
  bool verbose = false;
  std::optional<svp::builder::RuntimeToolSelection> runtime_tools;
};

struct InterlaceCliOptions {
  // interlace create
  std::string ic_source;
  std::string ic_out;
  std::string ic_staging;
  std::string ic_model_cache;
  std::string ic_ffprobe = "ffprobe";
  std::string ic_ffmpeg = "ffmpeg";
  std::string ic_probe_json;
  std::string ic_sherpa_lib;
  svp::vision::InferencePerformanceOptions ic_performance;
  std::string ic_visual_tracking_quality{
      svp::vision::kDefaultVisualTrackingQualityName};
  svp::builder::CapabilitySwitches ic_capability_switches;
  bool ic_no_blake3 = false;
  bool ic_core_only = false;
  bool ic_allow_fallback = false;
  bool ic_force_single = false;
  bool ic_serial_pipeline = false;
  std::optional<int> ic_max_resolution;
  bool ic_resume = false;
  bool ic_fresh = false;
  std::string ic_progress_mode = "auto";
  std::string ic_run_report_path;
  bool ic_quiet = false;
  bool ic_distributed = false;
  std::size_t ic_require_workers = 0;
  std::optional<std::size_t> ic_max_workers;
  // Filled by apply_cli_runtime_tools() after parsing.
  std::optional<svp::builder::RuntimeToolSelection> ic_runtime_tools;

  // interlace validate
  std::string iv_svpi;
  std::string iv_media;
  std::string iv_ffprobe = "ffprobe";
  std::string iv_codes;
  bool iv_json = false;
  std::string iv_progress_mode = "auto";
  bool iv_quiet = false;

  // interlace inspect
  std::string ii_svpi;
  bool ii_json = false;

  // interlace extract
  std::string ie_svp;
  std::string ie_out_dir;
  std::string ie_ffprobe = "ffprobe";
  std::string ie_codes;
  std::string ie_progress_mode = "auto";
  bool ie_quiet = false;

  // interlace recombine
  std::string ir_media;
  std::string ir_svpi;
  std::string ir_out;
  std::string ir_staging;
  std::string ir_ffprobe = "ffprobe";
  std::string ir_codes;
  std::string ir_progress_mode = "auto";
  bool ir_quiet = false;

  // interlace create-batch
  std::string cb_source_dir;
  std::string cb_out_dir;
  std::string cb_model_cache;
  std::string cb_ffprobe = "ffprobe";
  std::string cb_ffmpeg = "ffmpeg";
  std::string cb_staging;
  std::string cb_sherpa_lib;
  std::string cb_output_format = "svpi";
  std::string cb_visibility = "visible";
  svp::vision::InferencePerformanceOptions cb_performance;
  std::string cb_visual_tracking_quality{
      svp::vision::kDefaultVisualTrackingQualityName};
  svp::builder::CapabilitySwitches cb_capability_switches;
  int cb_jobs = 1;
  bool cb_recursive = false;
  bool cb_no_blake3 = false;
  bool cb_replace_mismatched = false;
  bool cb_overwrite = false;
  bool cb_json = false;
  bool cb_core_only = false;
  bool cb_allow_fallback = false;
  bool cb_force_single = false;
  bool cb_serial_pipeline = false;
  std::string cb_progress_mode = "auto";
  bool cb_quiet = false;
  bool cb_distributed = false;
  std::size_t cb_require_workers = 0;
  std::optional<std::size_t> cb_max_workers;
  // --coordinators (M6): other Macs that each build one item at a time.
  std::vector<std::string> cb_coordinators;

  // interlace scan
  std::string sc_source_dir;
  bool sc_recursive = false;
  bool sc_json = false;
  std::string sc_ffprobe = "ffprobe";
  std::string sc_codes;

  // interlace validate-batch
  std::string vb_source_dir;
  bool vb_recursive = false;
  bool vb_json = false;
  std::string vb_ffprobe = "ffprobe";
  std::string vb_codes;
  std::string vb_progress_mode = "auto";
  bool vb_quiet = false;

  // interlace complete-identity
  std::string ci_svpi;
  std::string ci_media;
  std::string ci_ffprobe = "ffprobe";
  std::string ci_codes;
  std::string ci_progress_mode = "auto";
  bool ci_quiet = false;

  // interlace complete-identity-batch
  std::string cib_source_dir;
  bool cib_recursive = false;
  bool cib_json = false;
  std::string cib_ffprobe = "ffprobe";
  std::string cib_codes;
  std::string cib_progress_mode = "auto";
  bool cib_quiet = false;

  // subcommand pointers (set by register_cli)
  CLI::App* ic_create_sub = nullptr;
  CLI::App* iv_validate_sub = nullptr;
  CLI::App* ii_inspect_sub = nullptr;
  CLI::App* ie_extract_sub = nullptr;
  CLI::App* ir_recombine_sub = nullptr;
  CLI::App* cb_create_batch_sub = nullptr;
  CLI::App* sc_scan_sub = nullptr;
  CLI::App* vb_validate_batch_sub = nullptr;
  CLI::App* ci_complete_sub = nullptr;
  CLI::App* cib_complete_batch_sub = nullptr;

  // Not a command-line option: set only by the builder test host
  // (BuildPipelineOptions::embedding_generator). Empty in svp-builder.
  svp::builder::EmbeddingGenerator embedding_generator;
  // Not a command-line option: set only by the builder test host
  // (BuildPipelineOptions::draft_verdict). Empty in svp-builder.
  svp::builder::DraftPublicationVerdict draft_verdict;
};

struct TransportCliOptions {
  std::string embed_container;
  std::string embed_svpi;
  std::string embed_out;
  std::string embed_ffprobe = "ffprobe";
  std::string embed_codes;
  bool embed_replace = false;
  bool embed_overwrite = false;

  std::string extract_container;
  std::string extract_out;
  std::string extract_codes;
  bool extract_overwrite = false;

  std::string strip_container;
  std::string strip_out;
  bool strip_overwrite = false;

  CLI::App* embed_sub = nullptr;
  CLI::App* extract_sub = nullptr;
  CLI::App* strip_sub = nullptr;
};

struct CliContext {
  ProbeCliOptions probe_opts;
  BuildCliOptions build_opts;
  BuildBatchCliOptions build_batch_opts;
  InterlaceCliOptions interlace_opts;
  TransportCliOptions transport_opts;

  DiarizeCliOptions diarize_opts;
  DiarizeReplayCliOptions diarize_replay_opts;

#if defined(__APPLE__)
  // `workers ...` and `worker ...` (workers/workers_cli.hpp).
  svp::builder::workers::WorkersCliOptions workers_opts;
  svp::builder::workers::WorkerCliOptions worker_opts;
#endif

  // Every --ffmpeg/--ffprobe/--sherpa-lib option (cli_runtime_tools.hpp).
  std::vector<RuntimeToolBinding> runtime_tool_bindings;

  CLI::App* probe_subcommand = nullptr;
  CLI::App* build_subcommand = nullptr;
  CLI::App* build_batch_subcommand = nullptr;
  CLI::App* diarize_subcommand = nullptr;
  CLI::App* diarize_replay_subcommand = nullptr;
  CLI::App* interlace_subcommand = nullptr;
  CLI::App* transport_subcommand = nullptr;

  CLI::App* ic_create = nullptr;
  CLI::App* iv_validate = nullptr;
  CLI::App* ii_inspect = nullptr;
  CLI::App* ie_extract = nullptr;
  CLI::App* ir_recombine = nullptr;
  CLI::App* transport_embed = nullptr;
  CLI::App* transport_extract = nullptr;
  CLI::App* transport_strip = nullptr;
  CLI::App* cb_create_batch = nullptr;
  CLI::App* sc_scan = nullptr;
  CLI::App* vb_validate_batch = nullptr;
  CLI::App* ci_complete = nullptr;
  CLI::App* cib_complete_batch = nullptr;
};

void register_cli(CLI::App& app, CliContext& context);

// Human/JSON renderer for --progress/--quiet; nullptr on an invalid mode.
std::shared_ptr<svp::builder::BuildProgressSink> resolve_cli_render_sink(
    const std::string& mode,
    bool quiet,
    CLI::App* subcommand);

// Renderer wrapped in a progress timeline so every event carries t_ms/seq.
std::shared_ptr<svp::builder::BuildProgressSink> resolve_cli_progress_sink(
    const std::string& mode,
    bool quiet,
    CLI::App* subcommand);

int run_probe_command(const ProbeCliOptions& options);

int run_build_command(const BuildCliOptions& options, CLI::App* build_subcommand);

int run_build_batch_command(const BuildBatchCliOptions& options, CLI::App* subcommand);

int run_diarize_command(const DiarizeCliOptions& options);

int run_diarize_replay_command(const DiarizeReplayCliOptions& options);

int run_interlace_command(const InterlaceCliOptions& options);
int run_transport_command(const TransportCliOptions& options);

int run_selected_command(const CliContext& context);

void render_validate_output(const svp::builder::InterlaceValidateResult& result,
                            const std::string& svpi_path, bool json);
void render_inspect_output(const svp::builder::InterlaceInspectResult& result,
                           bool json);
void render_create_batch_output(const svp::builder::BatchCreateResult& result,
                                bool json);
void render_scan_output(const svp::builder::ScanResult& result, bool json);
void render_validate_batch_output(const svp::builder::BatchValidateResult& result,
                                  bool json);
void render_complete_identity_batch_output(
    const svp::builder::CompleteIdentityBatchResult& result, bool json);
