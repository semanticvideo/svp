#include "interlace_pipeline_options.hpp"

namespace svp::builder {

BuildPipelineOptions interlace_pipeline_options(const InterlaceCreateOptions& options,
                                                const std::filesystem::path& staging_dir,
                                                const std::filesystem::path& temp_svp_path) {
  BuildPipelineOptions pipeline_opts;
  pipeline_opts.source_path = options.source_path;
  pipeline_opts.capture_source_path = options.capture_source_path;
  pipeline_opts.capture = options.capture;
  pipeline_opts.probe_json_path = options.probe_json_path;
  pipeline_opts.ffprobe_path = options.ffprobe_path;
  pipeline_opts.ffmpeg_path = options.ffmpeg_path;
  pipeline_opts.output_path = temp_svp_path;
  pipeline_opts.staging_dir = staging_dir;
  pipeline_opts.model_cache_dir = options.model_cache_dir;
  pipeline_opts.stop_after = BuildStage::package_skeleton;
  pipeline_opts.performance = options.performance;
  pipeline_opts.visual_tracking_quality = options.visual_tracking_quality;
  pipeline_opts.capability_switches = options.capability_switches;
  pipeline_opts.sherpa_lib_path = options.sherpa_lib_path;
  pipeline_opts.allow_fallback_diarization = options.allow_fallback_diarization;
  pipeline_opts.force_single_speaker = options.force_single_speaker;
  pipeline_opts.serial_pipeline = options.serial_pipeline;
  pipeline_opts.distributed = options.distributed;
  pipeline_opts.thread_plan = options.thread_plan;
  pipeline_opts.embedding_generator = options.embedding_generator;
  pipeline_opts.draft_verdict = options.draft_verdict;
  pipeline_opts.reset_staging_before_stages = true;
  pipeline_opts.participation = options.participation;
  pipeline_opts.quiet = options.quiet;
  // Binding and the SVPI write are tasks of the same journaled build, and the
  // journal belongs to the .svpi the user asked for.
  pipeline_opts.journal_mode = options.journal_mode;
  pipeline_opts.journal_output_path = options.output_path;
  pipeline_opts.svpi = SvpiPublicationOptions{
      .svpi_path = options.output_path,
      .compute_full_blake3 = options.compute_full_blake3,
      .compute_chunk_proof = options.compute_chunk_proof};
  return pipeline_opts;
}

}  // namespace svp::builder
