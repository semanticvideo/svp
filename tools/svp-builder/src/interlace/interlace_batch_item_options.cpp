#include "interlace_batch_item_options.hpp"

namespace svp::builder {

InterlaceCreateOptions svpi_batch_item_options(const BatchCreateOptions& options,
                                               const std::filesystem::path& source_path,
                                               const std::filesystem::path& svpi_output_path,
                                               const std::string& staging_dir) {
  InterlaceCreateOptions opts;
  opts.source_path = source_path.string();
  opts.output_path = svpi_output_path.string();
  opts.ffprobe_path = options.ffprobe_path;
  opts.ffmpeg_path = options.ffmpeg_path;
  opts.compute_full_blake3 = !options.no_blake3;
  opts.staging_dir = staging_dir;
  opts.model_cache_dir = options.model_cache_dir;
  opts.sherpa_lib_path = options.sherpa_lib_path;
  opts.performance = options.performance;
  opts.visual_tracking_quality = options.visual_tracking_quality;
  opts.capability_switches = options.capability_switches;
  opts.core_only_diagnostic = options.core_only_diagnostic;
  opts.allow_fallback_diarization = options.allow_fallback_diarization;
  opts.force_single_speaker = options.force_single_speaker;
  opts.serial_pipeline = options.serial_pipeline;
  return opts;
}

InterlaceCreateOptions embedded_batch_item_options(const BatchCreateOptions& options,
                                                   const std::filesystem::path& source_path,
                                                   const std::string& staging_dir) {
  InterlaceCreateOptions create;
  create.source_path = source_path.string();
  create.staging_dir = staging_dir;
  create.model_cache_dir = options.model_cache_dir;
  create.ffprobe_path = options.ffprobe_path;
  create.ffmpeg_path = options.ffmpeg_path;
  create.sherpa_lib_path = options.sherpa_lib_path;
  create.performance = options.performance;
  create.visual_tracking_quality = options.visual_tracking_quality;
  create.capability_switches = options.capability_switches;
  create.core_only_diagnostic = options.core_only_diagnostic;
  create.allow_fallback_diarization = options.allow_fallback_diarization;
  create.force_single_speaker = options.force_single_speaker;
  create.serial_pipeline = options.serial_pipeline;
  // create-batch has no --resume or --fresh: each run builds every item from
  // the start, replacing the journal a failed or interrupted run of the item
  // kept, as build-batch does.
  create.journal_mode = RecoveryJournalMode::fresh;
  return create;
}

}  // namespace svp::builder
