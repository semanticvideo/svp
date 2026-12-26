#include "build_pipeline_internal.hpp"
#include "processor_provenance.hpp"

#include "svp/package/timeline_writer.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/foundation_color_staging.hpp"
#include "svp/vision/shot_detection/shot_frames.hpp"
#include "svp/vision/shot_detection/shot_scenes.hpp"
#include "svp/vision/shot_detection/timeline_color_input.hpp"

#include <cstdint>
#include <exception>
#include <string>

namespace svp::builder {
namespace {

namespace shots = svp::vision::shot_detection;

void write_color_files(const std::filesystem::path& staging_dir,
                       const svp::vision::FoundationColorStagingArtifact& artifact) {
  write_jsonl_file(staging_dir / "colors" / "color_observations.jsonl",
                   svp::vision::color_observation_records_to_jsonl_array(artifact.records.records));
  write_json_file(staging_dir / "colors" / "color_summary.json", artifact.records.color_summary);
  write_json_file(staging_dir / "colors" / "color_absence.json", artifact.records.color_absence);
}

// Every shot's first and last frame, at the canonical raster, registered in
// the frame catalog as shot boundary frames.
svp::vision::DecodedCanonicalFrames decode_shot_frames(BuildPipelineContext& context,
                                                       const std::vector<std::int64_t>& times) {
  context.frame_catalog.extend_plan(times, svp::vision::kShotBoundaryFramePurpose);
  return svp::vision::decode_frames_at_source_times(
      context.plan, context.options.ffmpeg_path, context.plan.canonical_raster.width,
      context.plan.canonical_raster.height, times, &context.frame_catalog,
      svp::vision::kShotBoundaryFramePurpose, [&context](int current, int total) {
        if (total > 0) {
          emit_stage_progress(context, ProgressStageId::timeline,
                              static_cast<std::uint64_t>(current),
                              static_cast<std::uint64_t>(total), "frames");
        }
      });
}

nlohmann::json foundation_json(BuildPipelineContext& context,
                               const svp::vision::FoundationColorStagingArtifact& artifact,
                               const svp::package::TimelineWriteSummary& timeline,
                               const svp::vision::DecodedCanonicalFrames& shot_frames) {
  const std::filesystem::path& staging = context.staging_dir;
  nlohmann::json color = svp::vision::foundation_color_staging_artifact_to_json(artifact);
  color["staging_paths"] = {
      {"color_observations_jsonl", (staging / "colors" / "color_observations.jsonl").string()},
      {"color_summary_json", (staging / "colors" / "color_summary.json").string()},
      {"color_absence_json", (staging / "colors" / "color_absence.json").string()},
      {"processor_records_jsonl",
       stage_processor_fragment_path(staging, processor_fragment::kColor).string()},
      {"frames_jsonl", (staging / "timeline" / "frames.jsonl").string()},
      {"shots_jsonl", (staging / "timeline" / "shots.jsonl").string()},
      {"scenes_jsonl", (staging / "timeline" / "scenes.jsonl").string()},
  };
  color["timeline_summary"] = {
      {"frames_written", timeline.frames_written},
      {"shots_written", timeline.shots_written},
      {"scenes_written", timeline.scenes_written},
      {"frame_count", timeline.frame_count},
      {"shot_count", timeline.shot_count},
      {"scene_count", timeline.scene_count},
  };
  color["shot_frames"] = {
      {"frames_attempted", shot_frames.frames_attempted},
      {"frames_decoded", shot_frames.frames_decoded},
      {"frames_missed", shot_frames.frames_missed},
  };
  return color;
}

}  // namespace

std::vector<std::int64_t> run_timeline_stage(BuildPipelineContext& context,
                                             const svp::vision::RealFrameSamplingResult& color,
                                             const shots::ShotDetectionResult& detection) {
  const std::vector<std::int64_t> times = shots::shot_boundary_timestamps(detection.shots);
  svp::vision::FoundationColorStagingArtifact artifact;
  svp::package::TimelineWriteSummary timeline;
  svp::vision::DecodedCanonicalFrames shot_frames;
  try {
    shot_frames = decode_shot_frames(context, times);
    if (shot_frames.frames_missed > 0) {
      emit_warning(context, ProgressStageId::timeline,
                   std::to_string(shot_frames.frames_missed) +
                       " shot boundary frame(s) did not decode: " + shot_frames.skipped_reason);
    }

    std::vector<svp::vision::ColorRasterFrame> frames = color.input.frames;
    for (svp::vision::ColorRasterFrame& frame : shot_frames.frames) {
      frames.push_back(std::move(frame));
    }
    const std::int64_t duration_us = svp::vision::compute_media_duration_us(context.plan);
    const std::vector<shots::TimelineShot> timeline_shots =
        shots::name_shot_frames(detection.shots, frames, duration_us);
    const std::vector<shots::TimelineScene> scenes =
        shots::group_shots_into_scenes(timeline_shots, frames);

    artifact = svp::vision::build_color_staging_artifact(
        context.plan, color, shots::timeline_color_input(std::move(frames), timeline_shots, scenes));
    write_color_files(context.staging_dir, artifact);

    const nlohmann::json shot_detection = detection.shots.empty()
                                              ? nlohmann::json()
                                              : shots::shot_detection_parameters(detection);
    timeline = svp::package::write_timeline_artifacts(
        context.staging_dir, context.plan,
        {artifact.sampling_input.frames, timeline_shots, scenes, shot_detection});
  } catch (const std::exception& error) {
    emit_stage_failed(context, ProgressStageId::timeline, error.what());
    throw;
  }

  write_stage_processor_fragment(context.staging_dir, processor_fragment::kColor,
                                 {artifact.processor_provenance, timeline.processor});
  context.output["foundation_color_staging"] =
      foundation_json(context, artifact, timeline, shot_frames);
  return times;
}

}  // namespace svp::builder
