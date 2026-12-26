#include "svp/vision/foundation_color_staging.hpp"

#include "svp/vision/foundation_color_observations.hpp"
#include "svp/vision/real_frame_color_sampling.hpp"

#include <stdexcept>
#include <string>

namespace svp::vision {
namespace {

// canonical_raster_basis records the actual decoding target.
nlohmann::json make_real_processor_provenance(
    const std::string& provenance_id,
    const media::MediaIngestPlan& plan) {
  const std::string raster_basis =
      "ffmpeg_decoded_canonical_raster_" +
      std::to_string(plan.canonical_raster.width) + "x" +
      std::to_string(plan.canonical_raster.height);

  return {
      {"id", provenance_id},
      {"processor_type", "color_bucket_quantizer"},
      {"processor_version", "svp-vision-real-frame-color-staging-v1"},
      {"runtime", "deterministic_cpp"},
      {"execution_provider", "cpu"},
      {"model_refs", nlohmann::json::array()},
      {"color_space", registered_color_space()},
      {"color_bucket_registry_version", registered_color_bucket_version()},
      {"quantization_method", "deterministic_srgb8_registered_bucket_quantization"},
      {"sampling_basis", {"full_frame", "keyframe_full_frame"}},
      {"canonical_raster_basis", raster_basis},
      {"rounding_and_precision_rules",
       "coverage ratios are exact sample-count fractions serialized as JSON numbers"},
      {"target_types", {"frame", "scene", "shot"}},
      {"shot_sampling_basis", "first_and_last_frame_of_each_shot"},
      {"scene_sampling_basis", "first_and_last_frame_of_each_shot_in_the_scene"},
      {"quality_metrics",
       {{"quality_score", "1.0 for non-empty deterministic foundation samples"}}},
  };
}

nlohmann::json make_real_manifest(const ColorObservationRecordPlan& records,
                                  const std::string& provenance_id,
                                  const media::MediaIngestPlan& plan,
                                  const RealFrameSamplingResult& sampling_result,
                                  const ColorFrameSamplingInput& input) {
  // Two execution states, both over frames decoded from the source:
  //
  //  real_frame_decoding_partial
  //      some timestamps decoded, some missed; observations come from the
  //      decoded subset.
  //
  //  real_frame_decoding_succeeded
  //      all targeted timestamps decoded.
  const std::string execution_state = sampling_result.frames_missed > 0
      ? "real_frame_decoding_partial"
      : "real_frame_decoding_succeeded";

  const std::string raster_source =
      "ffmpeg decoded " + std::to_string(sampling_result.frames_decoded) +
      " frame(s) scaled to " +
      std::to_string(plan.canonical_raster.width) + "x" +
      std::to_string(plan.canonical_raster.height) +
      (sampling_result.frames_missed > 0
           ? " (" + std::to_string(sampling_result.frames_missed) + " missed)"
           : "");

  return {
      {"schema_version", "svp-builder-foundation-color-staging-v1"},
      {"execution_state", execution_state},
      {"input_kind", "real_decoded_canonical_raster_frames"},
      {"real_media_frame_decoding_run", sampling_result.real_decoding_succeeded},
      {"real_decoding_attempted", sampling_result.real_decoding_attempted},
      {"frames_attempted", sampling_result.frames_attempted},
      {"frames_decoded", sampling_result.frames_decoded},
      {"frames_missed", sampling_result.frames_missed},
      {"canonical_raster_frame_source", raster_source},
      {"source_path", plan.source_path.string()},
      {"canonical_raster_width", plan.canonical_raster.width},
      {"canonical_raster_height", plan.canonical_raster.height},
      {"frame_count", static_cast<int>(input.frames.size())},
      {"scene_count", static_cast<int>(input.scenes.size())},
      {"shot_count", static_cast<int>(input.shots.size())},
      {"package_writer_run", false},
      {"valid_svp_package_written", false},
      {"color_observation_count", records.records.size()},
      {"color_summary_written", true},
      {"color_absence_written", true},
      {"processor_provenance_written", true},
      {"provenance_id", provenance_id},
      {"notes",
       {"frames_missed > 0 means some timestamps were skipped; observations use decoded subset.",
        "This manifest describes the color stage, which writes no package: "
        "package_writer_run and valid_svp_package_written are always false here."}},
  };
}

}  // namespace

nlohmann::json foundation_color_staging_artifact_to_json(
    const FoundationColorStagingArtifact& artifact) {
  return {
      {"manifest", artifact.manifest},
      {"colors",
       {{"color_observations",
         color_observation_records_to_jsonl_array(artifact.records.records)},
        {"color_summary", artifact.records.color_summary},
        {"color_absence", artifact.records.color_absence}}},
      {"provenance", {{"processors", {artifact.processor_provenance}}}},
  };
}

RealFrameSamplingResult sample_source_colors(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    FrameCatalog* frame_catalog,
    FrameProgressCallback on_progress) {
  RealFrameSamplingResult sampled =
      build_real_frame_color_sampling_input(plan, ffmpeg_path, frame_catalog, on_progress);
  if (!sampled.real_decoding_succeeded) {
    throw std::runtime_error(
        "color sampling read no video frame at its sampled times from " +
        plan.source_path.string() +
        ": " + sampled.skipped_reason);
  }
  return sampled;
}

FoundationColorStagingArtifact build_color_staging_artifact(
    const media::MediaIngestPlan& plan,
    const RealFrameSamplingResult& sampled,
    ColorFrameSamplingInput input) {
  constexpr const char* provenance_id = "processor_color_quantizer_0001";

  FoundationColorStagingArtifact artifact;
  artifact.sampling_input = std::move(input);
  artifact.records = build_foundation_color_observations(
      artifact.sampling_input,
      FoundationColorObservationOptions{provenance_id, 1});
  artifact.processor_provenance =
      make_real_processor_provenance(provenance_id, plan);
  artifact.manifest = make_real_manifest(artifact.records, provenance_id, plan, sampled,
                                         artifact.sampling_input);
  return artifact;
}

}  // namespace svp::vision
