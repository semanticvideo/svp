#include "cli_context.hpp"
#include "batch_coordinators_cli.hpp"
#include "distributed_cli.hpp"
#include "resize/resize_geometry.hpp"

#if defined(__APPLE__)
#include "svp/exec/remote/static_peers.hpp"
#endif

#include <limits>
#include <string>

namespace {

void add_pipeline_performance_options(
    CLI::App& command,
    svp::vision::InferencePerformanceOptions& options) {
  command
      .add_option("--ocr-performance", options.ocr_performance_profile,
                  "OCR performance profile: serial, background, conservative, or fast")
      ->check(CLI::IsMember({"serial", "background", "conservative", "fast"}));
}

// RC2 §21 recovery journal flags. Without either, an existing journal for the
// output stops the build with instructions instead of being reused or deleted.
void add_recovery_journal_flags(CLI::App& command, bool& resume, bool& fresh) {
  auto* resume_flag = command.add_flag(
      "--resume", resume,
      "Continue an interrupted build from its recovery journal (<out>-journal/) "
      "after verifying the source and every completed artifact");
  auto* fresh_flag = command.add_flag(
      "--fresh", fresh,
      "Discard any recovery journal for this output and start the build over");
  resume_flag->excludes(fresh_flag);
}

// --max-resolution (resize/resized_source.hpp): the displayed short side of the
// media the package describes. The floor keeps resized media at least as large
// as the canonical analysis raster.
void add_max_resolution_option(CLI::App& command, std::optional<int>& max_resolution) {
  command
      .add_option("--max-resolution", max_resolution,
                  "Build from the video resized so its displayed short side is this long (at "
                  "least " +
                      std::to_string(svp::builder::resize::kMinimumMaxResolution) +
                      ") when it is longer; the resized video is written beside the output and "
                      "the package describes it, never the source")
      ->check(CLI::Range(svp::builder::resize::kMinimumMaxResolution,
                         std::numeric_limits<int>::max()));
}

void add_visual_tracking_quality_option(
    CLI::App& command,
    std::string& quality) {
  command
      .add_option("--visual-tracking-quality", quality,
                  "Visual tracking quality: off, low, medium, or high")
      ->check(CLI::IsMember({"off", "low", "medium", "high"}));
}

void add_capability_switch_options(
    CLI::App& command,
    svp::builder::CapabilitySwitches& switches) {
  for (const svp::builder::CapabilitySwitchField& field :
       svp::builder::capability_switch_fields()) {
    command
        .add_option(std::string(field.flag), switches.*field.member, std::string(field.help))
        ->check(CLI::IsMember({std::string(svp::builder::kCapabilitySwitchOn),
                               std::string(svp::builder::kCapabilitySwitchOff)}));
  }
}

}  // namespace

void register_cli(CLI::App& app, CliContext& context) {
  auto& probe_opts = context.probe_opts;
  auto& build_opts = context.build_opts;
  auto& opts = context.interlace_opts;
  auto& transport_opts = context.transport_opts;
  using svp::builder::RuntimeTool;
  const auto tool_option = [&context](CLI::App& command, const std::string& flag,
                                      std::string& target, RuntimeTool tool) {
    add_runtime_tool_option(context.runtime_tool_bindings, command, flag, target, tool);
  };

  // --- probe subcommand ---
  auto* probe = app.add_subcommand(
      "probe", "Read deterministic media probe metadata and compute SVP timing data");
  probe->add_option("source", probe_opts.source_path, "Source media path")->required();
  probe->add_option("--probe-json", probe_opts.probe_json_path,
                    "Precomputed media probe JSON; skips running ffprobe");
  tool_option(*probe, "--ffprobe", probe_opts.ffprobe_path, RuntimeTool::ffprobe);
  probe->add_flag("--json", probe_opts.json_output, "Emit JSON");
  context.probe_subcommand = probe;

  // --- build subcommand ---
  auto* build = app.add_subcommand(
      "build", "Build an SVP package from source media");
  build->add_option("source", build_opts.source_path, "Source media path")->required();
  build->add_option("--probe-json", build_opts.probe_json_path,
                    "Precomputed media probe JSON; skips running ffprobe");
  tool_option(*build, "--ffprobe", build_opts.ffprobe_path, RuntimeTool::ffprobe);
  tool_option(*build, "--ffmpeg", build_opts.ffmpeg_path, RuntimeTool::ffmpeg);
  build->add_option("--out", build_opts.output_path,
                    "Output artifact path")
      ->required();
  build->add_option("--output-format", build_opts.output_format,
                    "Output representation: svp, svpi, or embedded-svpi")
      ->check(CLI::IsMember({"svp", "svpi", "embedded-svpi"}));
  build->add_flag("--overwrite", build_opts.overwrite,
                  "Explicitly allow replacing a non-SVP output path atomically");
  build->add_option("--staging-dir", build_opts.staging_dir,
                    "Directory for staged builder outputs");
  build->add_option("--model-cache", build_opts.model_cache_dir,
                    "Path to SVP model cache directory containing model bundles");
  build->add_option("--stop-after", build_opts.stop_after,
                    "Diagnostic partial-stage stop: media-ingest, audio, vision-plan, "
                    "foundation-color, foundation-ocr, package");
  add_pipeline_performance_options(*build, build_opts.performance);
  add_visual_tracking_quality_option(
      *build, build_opts.visual_tracking_quality);
  add_capability_switch_options(*build, build_opts.capability_switches);
  add_max_resolution_option(*build, build_opts.max_resolution);
  build
      ->add_option("--coordinators", build_opts.coordinators,
                   "Other Macs (pairing ids or user@host of this Mac's paired workers, comma "
                   "separated, or `all` for every one) that may coordinate this video while "
                   "this Mac coordinates another build that also passes --coordinators; with "
                   "--distributed it is spread over that Mac's workers, and the output and run "
                   "report come back here")
      ->delimiter(',');
  tool_option(*build, "--sherpa-lib", build_opts.sherpa_lib_path,
              RuntimeTool::sherpa_onnx);
  build->add_flag("--allow-fallback-diarization", build_opts.allow_fallback_diarization,
                  "Proceed without diarization if sherpa-onnx is not available. "
                  "Speaker data will be fabricated fallback, not real. NOT RECOMMENDED.");
  build->add_flag("--force-single-speaker", build_opts.force_single_speaker,
                  "Skip Sherpa diarization entirely and emit one speaker segment. "
                  "Use when you know the clip contains only one speaker.");
  build->add_flag("--serial", build_opts.serial_pipeline,
                  "Run per-video semantic pipeline stages serially instead of overlapping ASR/OCR work");
  add_recovery_journal_flags(*build, build_opts.resume, build_opts.fresh);
  add_distributed_flags(*build, build_opts.distributed, build_opts.require_workers,
                        build_opts.max_workers);
  build->add_option("--progress", build_opts.progress_mode,
                    "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  build->add_option("--run-report", build_opts.run_report_path,
                    "Write a JSON report of per-stage timing and resources, the Macs "
                    "that took part, and the files the build left to this path "
                    "(written even when the build fails)");
  build->add_flag("--quiet", build_opts.quiet,
                  "Suppress progress output; print only final success/failure");
  build->add_flag("--verbose", build_opts.verbose,
                  "Include detailed diagnostics and full validation findings");
  context.build_subcommand = build;

  // --- build-batch subcommand (M6) ---
  auto& batch_opts = context.build_batch_opts;
  auto* build_batch = app.add_subcommand(
      "build-batch",
      "Build many videos, each as `build` would, spread over this Mac and --coordinators");
  build_batch->add_option("sources", batch_opts.sources, "Source media paths")->required();
  build_batch->add_option("--out-dir", batch_opts.out_dir,
                          "Directory for the outputs: <stem>.svp, <stem>.svpi, or (embedded "
                          "SVPI) the source's file name")
      ->required();
  build_batch->add_option("--output-format", batch_opts.output_format,
                          "Output representation: svp, svpi, or embedded-svpi")
      ->check(CLI::IsMember({"svp", "svpi", "embedded-svpi"}));
  tool_option(*build_batch, "--ffprobe", batch_opts.ffprobe_path, RuntimeTool::ffprobe);
  tool_option(*build_batch, "--ffmpeg", batch_opts.ffmpeg_path, RuntimeTool::ffmpeg);
  build_batch->add_option("--staging-dir", batch_opts.staging_dir,
                          "Directory for staged builder outputs (one subdirectory per video)");
  build_batch->add_option("--model-cache", batch_opts.model_cache_dir,
                          "Path to SVP model cache directory containing model bundles");
  add_pipeline_performance_options(*build_batch, batch_opts.performance);
  add_visual_tracking_quality_option(*build_batch, batch_opts.visual_tracking_quality);
  add_capability_switch_options(*build_batch, batch_opts.capability_switches);
  tool_option(*build_batch, "--sherpa-lib", batch_opts.sherpa_lib_path,
              RuntimeTool::sherpa_onnx);
  build_batch->add_flag("--allow-fallback-diarization", batch_opts.allow_fallback_diarization,
                        "Proceed without diarization if sherpa-onnx is not available. "
                        "Speaker data will be fabricated fallback, not real. NOT RECOMMENDED.");
  build_batch->add_flag("--force-single-speaker", batch_opts.force_single_speaker,
                        "Skip Sherpa diarization entirely and emit one speaker segment");
  build_batch->add_flag("--serial", batch_opts.serial_pipeline,
                        "Run each video's semantic pipeline stages serially");
  auto* batch_resume = build_batch->add_flag(
      "--resume", batch_opts.resume,
      "Keep outputs that are already complete and verified for their source; build the rest");
  auto* batch_fresh = build_batch->add_flag("--fresh", batch_opts.fresh,
                                            "Build every video again, replacing its output");
  batch_resume->excludes(batch_fresh);
  auto* batch_overwrite = build_batch->add_flag(
      "--overwrite", batch_opts.overwrite,
      "Replace existing outputs (every video is built again, as with --fresh)");
  batch_resume->excludes(batch_overwrite);
  add_distributed_flags(*build_batch, batch_opts.distributed, batch_opts.require_workers,
                        batch_opts.max_workers);
  add_coordinators_option(*build_batch, batch_opts.coordinators);
  build_batch->add_flag("--run-report", batch_opts.run_report,
                        "Write each video's JSON report of per-stage timing and resources "
                        "and the Macs that took part beside its output "
                        "(<output>.run-report.json)");
  build_batch->add_option("--progress", batch_opts.progress_mode,
                          "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  build_batch->add_flag("--quiet", batch_opts.quiet,
                        "Suppress progress output; print only the batch summary");
  build_batch->add_flag("--verbose", batch_opts.verbose,
                        "Include detailed diagnostics and full validation findings");
  context.build_batch_subcommand = build_batch;

  // --- diarize subcommand (diagnostic) ---
  auto* diarize = app.add_subcommand(
      "diarize", "Run Sherpa diarization on a WAV file without ASR (diagnostic)");
  diarize->add_option("wav", context.diarize_opts.wav_path,
                      "Path to 16kHz mono PCM WAV")->required();
  diarize->add_option("--model-dir", context.diarize_opts.model_dir,
                      "Sherpa diarization model directory")->required();
  tool_option(*diarize, "--sherpa-lib", context.diarize_opts.sherpa_lib_path,
              RuntimeTool::sherpa_onnx);
  diarize->add_option("--segments-jsonl", context.diarize_opts.segments_jsonl_path,
                      "Write diarization segments as JSONL for diagnostics");
  context.diarize_subcommand = diarize;

  // --- diarize-replay subcommand (diagnostic) ---
  auto* diarize_replay = app.add_subcommand(
      "diarize-replay",
      "Replay word-level speaker attribution from staged diarization artifacts");
  diarize_replay->add_option("--staging-dir",
                             context.diarize_replay_opts.staging_dir,
                             "Builder staging directory containing transcript and audio artifacts")
      ->required();
  diarize_replay->add_option("--model-dir",
                             context.diarize_replay_opts.model_dir,
                             "Sherpa diarization model directory");
  tool_option(*diarize_replay, "--sherpa-lib", context.diarize_replay_opts.sherpa_lib_path,
              RuntimeTool::sherpa_onnx);
  diarize_replay->add_option("--out-words-jsonl",
                             context.diarize_replay_opts.out_words_jsonl_path,
                             "Write replayed words JSONL with updated speaker_id values");
  diarize_replay->add_flag(
      "--microphone-reconciliation",
      context.diarize_replay_opts.microphone_reconciliation,
      "Replay multitrack microphone reconciliation from staged microphone WAVs and words");
  diarize_replay->add_flag(
      "--skip-fingerprints", context.diarize_replay_opts.skip_fingerprints,
      "Replay conservative multitrack behavior with fingerprint support unavailable");
  context.diarize_replay_subcommand = diarize_replay;

  // --- interlace subcommand ---
  auto* interlace = app.add_subcommand(
      "interlace", "SVPI sidecar operations");
  context.interlace_subcommand = interlace;

  // interlace create
  auto* ic_create = interlace->add_subcommand(
      "create", "Create a .svpi sidecar from source media");
  ic_create->add_option("source", opts.ic_source, "Source media path")->required();
  ic_create->add_option("--out", opts.ic_out, "Output .svpi path")->required();
  ic_create->add_option("--staging-dir", opts.ic_staging, "Staging directory");
  ic_create->add_option("--model-cache", opts.ic_model_cache, "Model cache directory");
  tool_option(*ic_create, "--ffprobe", opts.ic_ffprobe, RuntimeTool::ffprobe);
  tool_option(*ic_create, "--ffmpeg", opts.ic_ffmpeg, RuntimeTool::ffmpeg);
  ic_create->add_option("--probe-json", opts.ic_probe_json, "Precomputed probe JSON");
  tool_option(*ic_create, "--sherpa-lib", opts.ic_sherpa_lib, RuntimeTool::sherpa_onnx);
  add_pipeline_performance_options(*ic_create, opts.ic_performance);
  add_visual_tracking_quality_option(
      *ic_create, opts.ic_visual_tracking_quality);
  add_capability_switch_options(*ic_create, opts.ic_capability_switches);
  add_max_resolution_option(*ic_create, opts.ic_max_resolution);
  ic_create->add_flag("--no-blake3", opts.ic_no_blake3, "Skip full-file BLAKE3 computation");
  ic_create->add_flag("--core-only-diagnostic", opts.ic_core_only,
      "Emit core-only SVPI without running semantic pipeline (diagnostic mode)");
  ic_create->add_flag("--allow-fallback-diarization", opts.ic_allow_fallback,
      "Allow fallback diarization when sherpa-onnx is unavailable");
  ic_create->add_flag("--force-single-speaker", opts.ic_force_single,
      "Force single-speaker diarization");
  ic_create->add_flag("--serial", opts.ic_serial_pipeline,
      "Run per-video semantic pipeline stages serially instead of overlapping ASR/OCR work");
  add_recovery_journal_flags(*ic_create, opts.ic_resume, opts.ic_fresh);
  add_distributed_flags(*ic_create, opts.ic_distributed, opts.ic_require_workers,
                        opts.ic_max_workers);
  ic_create->add_option("--progress", opts.ic_progress_mode,
      "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  ic_create->add_option("--run-report", opts.ic_run_report_path,
      "Write a JSON report of per-stage timing and resources and the Macs that "
      "took part to this path (written even when creation fails)");
  ic_create->add_flag("--quiet", opts.ic_quiet,
      "Suppress progress output; print only final success/failure");
  context.ic_create = ic_create;
  opts.ic_create_sub = ic_create;

  // interlace validate
  auto* iv_validate = interlace->add_subcommand(
      "validate", "Validate a .svpi sidecar (structure and optional binding)");
  iv_validate->add_option("svpi", opts.iv_svpi, "SVPI file path")->required();
  iv_validate->add_option("--media", opts.iv_media, "Candidate media file for binding verification");
  tool_option(*iv_validate, "--ffprobe", opts.iv_ffprobe, RuntimeTool::ffprobe);
  iv_validate->add_option("--validation-codes", opts.iv_codes, "Validation codes registry path");
  iv_validate->add_flag("--json", opts.iv_json, "Emit JSON output");
  iv_validate->add_option("--progress", opts.iv_progress_mode,
      "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  iv_validate->add_flag("--quiet", opts.iv_quiet,
      "Suppress progress output; print only final success/failure");
  context.iv_validate = iv_validate;
  opts.iv_validate_sub = iv_validate;

  // interlace inspect
  auto* ii_inspect = interlace->add_subcommand(
      "inspect", "Inspect a .svpi sidecar");
  ii_inspect->add_option("svpi", opts.ii_svpi, "SVPI file path")->required();
  ii_inspect->add_flag("--json", opts.ii_json, "Emit JSON output");
  context.ii_inspect = ii_inspect;
  opts.ii_inspect_sub = ii_inspect;

  // interlace extract
  auto* ie_extract = interlace->add_subcommand(
      "extract", "Extract source media and .svpi from a .svp package");
  ie_extract->add_option("svp", opts.ie_svp, "SVP package path")->required();
  ie_extract->add_option("--out-dir", opts.ie_out_dir, "Output directory")->required();
  tool_option(*ie_extract, "--ffprobe", opts.ie_ffprobe, RuntimeTool::ffprobe);
  ie_extract->add_option("--validation-codes", opts.ie_codes, "Validation codes registry path");
  ie_extract->add_option("--progress", opts.ie_progress_mode,
      "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  ie_extract->add_flag("--quiet", opts.ie_quiet,
      "Suppress progress output; print only final success/failure");
  context.ie_extract = ie_extract;
  opts.ie_extract_sub = ie_extract;

  // interlace recombine
  auto* ir_recombine = interlace->add_subcommand(
      "recombine", "Recombine source media + .svpi into a .svp package");
  ir_recombine->add_option("media", opts.ir_media, "Source media file")->required();
  ir_recombine->add_option("svpi", opts.ir_svpi, "SVPI sidecar file")->required();
  ir_recombine->add_option("--out", opts.ir_out, "Output .svp path")->required();
  ir_recombine->add_option("--staging-dir", opts.ir_staging, "Staging directory");
  tool_option(*ir_recombine, "--ffprobe", opts.ir_ffprobe, RuntimeTool::ffprobe);
  ir_recombine->add_option("--validation-codes", opts.ir_codes, "Validation codes registry path");
  ir_recombine->add_option("--progress", opts.ir_progress_mode,
      "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  ir_recombine->add_flag("--quiet", opts.ir_quiet,
      "Suppress progress output; print only final success/failure");
  context.ir_recombine = ir_recombine;
  opts.ir_recombine_sub = ir_recombine;

  // interlace create-batch
  auto* cb_create_batch = interlace->add_subcommand(
      "create-batch", "Create SVPI sidecars or Embedded SVPI Transport media for a directory");
  cb_create_batch->add_option("source-dir", opts.cb_source_dir, "Directory containing source videos")->required();
  cb_create_batch->add_option("--out-dir", opts.cb_out_dir, "Output directory (default: same as source)");
  cb_create_batch->add_option("--model-cache", opts.cb_model_cache, "Model cache directory");
  tool_option(*cb_create_batch, "--ffprobe", opts.cb_ffprobe, RuntimeTool::ffprobe);
  tool_option(*cb_create_batch, "--ffmpeg", opts.cb_ffmpeg, RuntimeTool::ffmpeg);
  cb_create_batch->add_option("--staging-dir", opts.cb_staging, "Staging directory");
  tool_option(*cb_create_batch, "--sherpa-lib", opts.cb_sherpa_lib,
              RuntimeTool::sherpa_onnx);
  add_pipeline_performance_options(*cb_create_batch, opts.cb_performance);
  add_visual_tracking_quality_option(
      *cb_create_batch, opts.cb_visual_tracking_quality);
  add_capability_switch_options(*cb_create_batch, opts.cb_capability_switches);
  cb_create_batch->add_option("--jobs", opts.cb_jobs,
      "Maximum number of media files to process concurrently")
      ->check(CLI::PositiveNumber);
  cb_create_batch->add_option("--output-format", opts.cb_output_format,
      "Batch output representation: svpi or embedded-svpi")
      ->check(CLI::IsMember({"svpi", "embedded-svpi"}));
  cb_create_batch->add_option("--sidecar-visibility", opts.cb_visibility,
      "SVPI-only sidecar naming: visible, hidden, managed-dir")
      ->check(CLI::IsMember({"visible", "hidden", "managed-dir"}));
  cb_create_batch->add_flag("--recursive", opts.cb_recursive, "Search subdirectories recursively");
  cb_create_batch->add_flag("--no-blake3", opts.cb_no_blake3, "Skip full-file BLAKE3 computation");
  cb_create_batch->add_flag("--replace-mismatched", opts.cb_replace_mismatched,
      "Replace existing output artifacts that fail validation or binding verification");
  cb_create_batch->add_flag("--overwrite", opts.cb_overwrite,
      "Atomically replace source media in place (embedded-svpi only, no --out-dir)");
  cb_create_batch->add_flag("--json", opts.cb_json, "Emit JSON summary report");
  cb_create_batch->add_flag("--core-only-diagnostic", opts.cb_core_only,
      "Emit core-only SVPI without running semantic pipeline (diagnostic mode)");
  cb_create_batch->add_flag("--allow-fallback-diarization", opts.cb_allow_fallback,
      "Allow fallback diarization when sherpa-onnx is unavailable");
  cb_create_batch->add_flag("--force-single-speaker", opts.cb_force_single,
      "Force single-speaker diarization");
  cb_create_batch->add_flag("--serial", opts.cb_serial_pipeline,
      "Run each media item's semantic pipeline stages serially; --jobs still controls batch item concurrency");
  add_distributed_flags(*cb_create_batch, opts.cb_distributed, opts.cb_require_workers,
                        opts.cb_max_workers);
  add_coordinators_option(*cb_create_batch, opts.cb_coordinators);
  cb_create_batch->add_option("--progress", opts.cb_progress_mode,
      "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  cb_create_batch->add_flag("--quiet", opts.cb_quiet,
      "Suppress progress output; print only final success/failure");
  context.cb_create_batch = cb_create_batch;
  opts.cb_create_batch_sub = cb_create_batch;

  // interlace scan
  auto* sc_scan = interlace->add_subcommand(
      "scan", "Discover media/SVPI pairs in a directory");
  sc_scan->add_option("source-dir", opts.sc_source_dir, "Directory to scan")->required();
  sc_scan->add_flag("--recursive", opts.sc_recursive, "Search subdirectories recursively");
  sc_scan->add_flag("--json", opts.sc_json, "Emit JSON output");
  tool_option(*sc_scan, "--ffprobe", opts.sc_ffprobe, RuntimeTool::ffprobe);
  sc_scan->add_option("--validation-codes", opts.sc_codes, "Validation codes registry path");
  context.sc_scan = sc_scan;
  opts.sc_scan_sub = sc_scan;

  // interlace validate-batch
  auto* vb_validate_batch = interlace->add_subcommand(
      "validate-batch", "Validate all .svpi files in a directory");
  vb_validate_batch->add_option("source-dir", opts.vb_source_dir, "Directory to validate")->required();
  vb_validate_batch->add_flag("--recursive", opts.vb_recursive, "Search subdirectories recursively");
  vb_validate_batch->add_flag("--json", opts.vb_json, "Emit JSON output");
  tool_option(*vb_validate_batch, "--ffprobe", opts.vb_ffprobe, RuntimeTool::ffprobe);
  vb_validate_batch->add_option("--validation-codes", opts.vb_codes, "Validation codes registry path");
  vb_validate_batch->add_option("--progress", opts.vb_progress_mode,
      "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  vb_validate_batch->add_flag("--quiet", opts.vb_quiet,
      "Suppress progress output; print only final success/failure");
  context.vb_validate_batch = vb_validate_batch;
  opts.vb_validate_batch_sub = vb_validate_batch;

  // interlace complete-identity
  auto* ci_complete = interlace->add_subcommand(
      "complete-identity", "Complete pending full-file BLAKE3 identity for an SVPI");
  ci_complete->add_option("svpi", opts.ci_svpi, "SVPI file path")->required();
  ci_complete->add_option("--media", opts.ci_media, "Source media file")->required();
  tool_option(*ci_complete, "--ffprobe", opts.ci_ffprobe, RuntimeTool::ffprobe);
  ci_complete->add_option("--validation-codes", opts.ci_codes, "Validation codes registry path");
  ci_complete->add_option("--progress", opts.ci_progress_mode,
      "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  ci_complete->add_flag("--quiet", opts.ci_quiet,
      "Suppress progress output; print only final success/failure");
  context.ci_complete = ci_complete;
  opts.ci_complete_sub = ci_complete;

  // interlace complete-identity-batch
  auto* cib_complete_batch = interlace->add_subcommand(
      "complete-identity-batch", "Complete pending BLAKE3 identity for all SVPI files in a directory");
  cib_complete_batch->add_option("source-dir", opts.cib_source_dir, "Directory containing SVPI files")->required();
  cib_complete_batch->add_flag("--recursive", opts.cib_recursive, "Search subdirectories recursively");
  cib_complete_batch->add_flag("--json", opts.cib_json, "Emit JSON output");
  tool_option(*cib_complete_batch, "--ffprobe", opts.cib_ffprobe, RuntimeTool::ffprobe);
  cib_complete_batch->add_option("--validation-codes", opts.cib_codes, "Validation codes registry path");
  cib_complete_batch->add_option("--progress", opts.cib_progress_mode,
      "Progress output mode: auto, plain, json, none")
      ->check(CLI::IsMember({"auto", "plain", "json", "none"}));
  cib_complete_batch->add_flag("--quiet", opts.cib_quiet,
      "Suppress progress output; print only final success/failure");
  context.cib_complete_batch = cib_complete_batch;
  opts.cib_complete_batch_sub = cib_complete_batch;

  auto* transport = app.add_subcommand(
      "transport", "Embedded SVPI Transport operations for ISO BMFF media");
  context.transport_subcommand = transport;

  auto* transport_embed = transport->add_subcommand(
      "embed", "Embed one complete canonical SVPI without remuxing media");
  transport_embed->add_option(
      "container", transport_opts.embed_container,
      "Source ISO BMFF media container")->required();
  transport_embed->add_option(
      "svpi", transport_opts.embed_svpi,
      "Canonical SVPI path")->required();
  transport_embed->add_option(
      "--out", transport_opts.embed_out,
      "Output ISO BMFF media container")->required();
  tool_option(*transport_embed, "--ffprobe", transport_opts.embed_ffprobe,
              RuntimeTool::ffprobe);
  transport_embed->add_option(
      "--validation-codes", transport_opts.embed_codes,
      "Validation codes registry path");
  transport_embed->add_flag(
      "--replace-existing", transport_opts.embed_replace,
      "Replace existing embedded SVPI and produce exactly one UUID box");
  transport_embed->add_flag(
      "--overwrite", transport_opts.embed_overwrite,
      "Explicitly allow replacing the output path atomically");
  context.transport_embed = transport_embed;
  transport_opts.embed_sub = transport_embed;

  auto* transport_extract = transport->add_subcommand(
      "extract", "Extract the exact embedded SVPI byte stream");
  transport_extract->add_option(
      "container", transport_opts.extract_container,
      "Embedded ISO BMFF media container")->required();
  transport_extract->add_option(
      "--out", transport_opts.extract_out,
      "Output .svpi path")->required();
  transport_extract->add_option(
      "--validation-codes", transport_opts.extract_codes,
      "Validation codes registry path");
  transport_extract->add_flag(
      "--overwrite", transport_opts.extract_overwrite,
      "Explicitly allow replacing the output path atomically");
  context.transport_extract = transport_extract;
  transport_opts.extract_sub = transport_extract;

  auto* transport_strip = transport->add_subcommand(
      "strip", "Remove embedded SVPI and reconstruct the original container");
  transport_strip->add_option(
      "container", transport_opts.strip_container,
      "Embedded ISO BMFF media container")->required();
  transport_strip->add_option(
      "--out", transport_opts.strip_out,
      "Output clean ISO BMFF media container")->required();
  transport_strip->add_flag(
      "--overwrite", transport_opts.strip_overwrite,
      "Explicitly allow replacing the output path atomically");
  context.transport_strip = transport_strip;
  transport_opts.strip_sub = transport_strip;

#if defined(__APPLE__)
  svp::builder::workers::register_workers_cli(app, context.workers_opts, context.worker_opts);
  // Read now, so a mistake in the file stops the run before any command.
  app.add_option_function<std::string>(
         "--peers-file",
         [](const std::string& path) {
           try {
             svp::exec::remote::set_peers_file(path);
           } catch (const std::exception& error) {
             throw CLI::ValidationError("--peers-file", error.what());
           }
         },
         "Find workers in this file instead of with Bonjour, for networks without "
         "multicast (see Worker Fleet Setup). Give it before the command")
      ->envname("SVP_PEERS_FILE");
#endif
}
