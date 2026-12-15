#include "build_pipeline_internal.hpp"
#include "processor_provenance.hpp"

#include "svp/package/timeline_writer.hpp"
#include "svp/vision/foundation_color_staging.hpp"

#include <cstdint>
#include <exception>

namespace {

void write_foundation_color_staging_files(
    const std::filesystem::path& staging_dir,
    const svp::vision::FoundationColorStagingArtifact& artifact) {
  const nlohmann::json color_observations =
      svp::vision::color_observation_records_to_jsonl_array(
          artifact.records.records);
  svp::builder::write_jsonl_file(staging_dir / "colors" / "color_observations.jsonl",
                                 color_observations);
  svp::builder::write_json_file(staging_dir / "colors" / "color_summary.json",
                                artifact.records.color_summary);
  svp::builder::write_json_file(staging_dir / "colors" / "color_absence.json",
                                artifact.records.color_absence);
}

// The frames, shots, scenes and colors sampled from the source. Without one
// sampled frame the required timeline and color sections cannot be written
// (RC2 §20): the color stage fails, and the error stops the build.
svp::vision::FoundationColorStagingArtifact observe_source_colors(
    svp::builder::BuildPipelineContext& context) {
  using svp::builder::ProgressStageId;
  try {
    return svp::vision::build_real_frame_color_staging_artifact(
        context.plan, context.options.ffmpeg_path, &context.frame_catalog,
        [&context](int current, int total) {
          if (total > 0) {
            svp::builder::emit_stage_progress(context, ProgressStageId::color,
                                              static_cast<std::uint64_t>(current),
                                              static_cast<std::uint64_t>(total),
                                              "frames");
          }
        });
  } catch (const std::exception& error) {
    svp::builder::emit_stage_failed(context, ProgressStageId::color, error.what());
    throw;
  }
}

}  // namespace

namespace svp::builder {

void run_foundation_color_stage(BuildPipelineContext& context) {
  svp::vision::FoundationColorStagingArtifact color_artifact =
      observe_source_colors(context);
  write_foundation_color_staging_files(context.staging_dir, color_artifact);

  const svp::package::TimelineWriteSummary timeline_summary =
      svp::package::write_timeline_artifacts(context.staging_dir, context.plan, color_artifact);
  write_stage_processor_fragment(context.staging_dir, processor_fragment::kColor,
                                 {color_artifact.processor_provenance,
                                  timeline_summary.processor});

  nlohmann::json color_json =
      svp::vision::foundation_color_staging_artifact_to_json(color_artifact);

  for (auto& frame : color_artifact.sampling_input.frames) {
    frame.pixels.clear();
    frame.pixels.shrink_to_fit();
  }

  color_json["staging_paths"] = {
      {"color_observations_jsonl",
       (context.staging_dir / "colors" / "color_observations.jsonl").string()},
      {"color_summary_json",
       (context.staging_dir / "colors" / "color_summary.json").string()},
      {"color_absence_json",
       (context.staging_dir / "colors" / "color_absence.json").string()},
      {"processor_records_jsonl",
       stage_processor_fragment_path(context.staging_dir, processor_fragment::kColor)
           .string()},
      {"frames_jsonl",
       (context.staging_dir / "timeline" / "frames.jsonl").string()},
      {"shots_jsonl",
       (context.staging_dir / "timeline" / "shots.jsonl").string()},
      {"scenes_jsonl",
       (context.staging_dir / "timeline" / "scenes.jsonl").string()},
  };
  color_json["timeline_summary"] = {
      {"frames_written", timeline_summary.frames_written},
      {"shots_written", timeline_summary.shots_written},
      {"scenes_written", timeline_summary.scenes_written},
      {"frame_count", timeline_summary.frame_count},
      {"shot_count", timeline_summary.shot_count},
      {"scene_count", timeline_summary.scene_count}
  };
  context.output["foundation_color_staging"] = color_json;
}

}  // namespace svp::builder
