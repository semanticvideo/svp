#include "cli_build_options.hpp"

svp::builder::BuildPipelineOptions build_pipeline_options(const BuildCliOptions& options,
                                                          const std::string& capture_source_path,
                                                          svp::builder::BuildStage stop_after) {
  svp::builder::BuildPipelineOptions pipeline_options;
  pipeline_options.source_path = options.source_path;
  pipeline_options.capture_source_path = capture_source_path;
  pipeline_options.probe_json_path = options.probe_json_path;
  pipeline_options.ffprobe_path = options.ffprobe_path;
  pipeline_options.ffmpeg_path = options.ffmpeg_path;
  pipeline_options.output_path = options.output_path;
  pipeline_options.staging_dir = options.staging_dir;
  pipeline_options.model_cache_dir = options.model_cache_dir;
  pipeline_options.stop_after = stop_after;
  pipeline_options.performance = options.performance;
  pipeline_options.visual_tracking_quality = options.visual_tracking_quality;
  pipeline_options.capability_switches = options.capability_switches;
  pipeline_options.sherpa_lib_path = options.sherpa_lib_path;
  pipeline_options.allow_fallback_diarization = options.allow_fallback_diarization;
  pipeline_options.force_single_speaker = options.force_single_speaker;
  pipeline_options.serial_pipeline = options.serial_pipeline;
  pipeline_options.journal_mode = journal_mode_from_flags(options.resume, options.fresh);
  pipeline_options.runtime_tools = options.runtime_tools;
  pipeline_options.quiet = options.quiet;
  pipeline_options.verbose = options.verbose;
  pipeline_options.embedding_generator = options.embedding_generator;
  pipeline_options.draft_verdict = options.draft_verdict;
  return pipeline_options;
}

svp::builder::InterlaceCreateOptions build_interlace_options(
    const BuildCliOptions& options, const std::string& capture_source_path,
    const std::filesystem::path& output_path) {
  svp::builder::InterlaceCreateOptions create;
  create.source_path = options.source_path;
  create.capture_source_path = capture_source_path;
  create.output_path = output_path.string();
  create.staging_dir = options.staging_dir;
  create.model_cache_dir = options.model_cache_dir;
  create.ffprobe_path = options.ffprobe_path;
  create.ffmpeg_path = options.ffmpeg_path;
  create.probe_json_path = options.probe_json_path;
  create.sherpa_lib_path = options.sherpa_lib_path;
  create.performance = options.performance;
  create.visual_tracking_quality = options.visual_tracking_quality;
  create.capability_switches = options.capability_switches;
  create.allow_fallback_diarization = options.allow_fallback_diarization;
  create.force_single_speaker = options.force_single_speaker;
  create.serial_pipeline = options.serial_pipeline;
  create.journal_mode = journal_mode_from_flags(options.resume, options.fresh);
  create.quiet = options.quiet;
  create.embedding_generator = options.embedding_generator;
  create.draft_verdict = options.draft_verdict;
  return create;
}

void apply_build_parameters(const BuildCliOptions& options,
                            svp::builder::batch::VideoBuildParameters& parameters) {
  parameters.performance = options.performance;
  parameters.visual_tracking_quality = options.visual_tracking_quality;
  parameters.capability_switches = options.capability_switches;
  parameters.allow_fallback_diarization = options.allow_fallback_diarization;
  parameters.force_single_speaker = options.force_single_speaker;
  parameters.serial_pipeline = options.serial_pipeline;
  parameters.distributed = options.distributed;
  parameters.require_workers = options.require_workers;
  parameters.run_report = !options.run_report_path.empty();
}

void apply_build_batch_parameters(const BuildBatchCliOptions& options,
                                  svp::builder::batch::VideoBuildParameters& parameters) {
  parameters.performance = options.performance;
  parameters.visual_tracking_quality = options.visual_tracking_quality;
  parameters.capability_switches = options.capability_switches;
  parameters.allow_fallback_diarization = options.allow_fallback_diarization;
  parameters.force_single_speaker = options.force_single_speaker;
  parameters.serial_pipeline = options.serial_pipeline;
  parameters.distributed = options.distributed;
  parameters.require_workers = options.require_workers;
  parameters.run_report = options.run_report;
}

svp::builder::InterlaceCreateOptions interlace_create_options(const InterlaceCliOptions& opts,
                                                              const std::string& source_path,
                                                              const std::string& probe_json_path) {
  svp::builder::InterlaceCreateOptions ic_opts;
  ic_opts.source_path = source_path;
  ic_opts.capture_source_path = opts.ic_source;
  ic_opts.output_path = opts.ic_out;
  ic_opts.staging_dir = opts.ic_staging;
  ic_opts.model_cache_dir = opts.ic_model_cache;
  ic_opts.ffprobe_path = opts.ic_ffprobe;
  ic_opts.ffmpeg_path = opts.ic_ffmpeg;
  ic_opts.probe_json_path = probe_json_path;
  ic_opts.sherpa_lib_path = opts.ic_sherpa_lib;
  ic_opts.performance = opts.ic_performance;
  ic_opts.visual_tracking_quality = opts.ic_visual_tracking_quality;
  ic_opts.capability_switches = opts.ic_capability_switches;
  ic_opts.compute_full_blake3 = !opts.ic_no_blake3;
  ic_opts.core_only_diagnostic = opts.ic_core_only;
  ic_opts.allow_fallback_diarization = opts.ic_allow_fallback;
  ic_opts.force_single_speaker = opts.ic_force_single;
  ic_opts.serial_pipeline = opts.ic_serial_pipeline;
  ic_opts.journal_mode = journal_mode_from_flags(opts.ic_resume, opts.ic_fresh);
  ic_opts.quiet = opts.ic_quiet;
  ic_opts.embedding_generator = opts.embedding_generator;
  ic_opts.draft_verdict = opts.draft_verdict;
  return ic_opts;
}

svp::builder::BatchCreateOptions interlace_create_batch_options(
    const InterlaceCliOptions& opts, svp::builder::BatchOutputFormat output_format,
    svp::builder::SidecarVisibility visibility) {
  svp::builder::BatchCreateOptions cb_opts;
  cb_opts.source_dir = opts.cb_source_dir;
  cb_opts.out_dir = opts.cb_out_dir;
  cb_opts.model_cache_dir = opts.cb_model_cache;
  cb_opts.ffprobe_path = opts.cb_ffprobe;
  cb_opts.ffmpeg_path = opts.cb_ffmpeg;
  cb_opts.staging_dir = opts.cb_staging;
  cb_opts.sherpa_lib_path = opts.cb_sherpa_lib;
  cb_opts.performance = opts.cb_performance;
  cb_opts.visual_tracking_quality = opts.cb_visual_tracking_quality;
  cb_opts.capability_switches = opts.cb_capability_switches;
  cb_opts.jobs = opts.cb_jobs;
  cb_opts.recursive = opts.cb_recursive;
  cb_opts.output_format = output_format;
  cb_opts.visibility = visibility;
  cb_opts.no_blake3 = opts.cb_no_blake3;
  cb_opts.replace_mismatched = opts.cb_replace_mismatched;
  cb_opts.overwrite_sources = opts.cb_overwrite;
  cb_opts.core_only_diagnostic = opts.cb_core_only;
  cb_opts.allow_fallback_diarization = opts.cb_allow_fallback;
  cb_opts.force_single_speaker = opts.cb_force_single;
  cb_opts.serial_pipeline = opts.cb_serial_pipeline;
  return cb_opts;
}

void apply_create_batch_parameters(const InterlaceCliOptions& opts,
                                   svp::builder::BatchOutputFormat output_format,
                                   svp::builder::batch::VideoBuildParameters& parameters) {
  parameters.output_format = output_format == svp::builder::BatchOutputFormat::svpi
                                 ? svp::builder::batch::VideoOutputFormat::svpi
                                 : svp::builder::batch::VideoOutputFormat::embedded_svpi;
  parameters.performance = opts.cb_performance;
  parameters.visual_tracking_quality = opts.cb_visual_tracking_quality;
  parameters.capability_switches = opts.cb_capability_switches;
  parameters.allow_fallback_diarization = opts.cb_allow_fallback;
  parameters.force_single_speaker = opts.cb_force_single;
  parameters.serial_pipeline = opts.cb_serial_pipeline;
  parameters.compute_full_blake3 = !opts.cb_no_blake3;
  parameters.core_only_diagnostic = opts.cb_core_only;
  parameters.distributed = opts.cb_distributed;
  parameters.require_workers = opts.cb_require_workers;
  parameters.run_report = false;
}
