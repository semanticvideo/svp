#pragma once

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/color_frame_sampling.hpp"
#include "svp/vision/color_observation_records.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/frame_catalog.hpp"

#include <filesystem>
#include <nlohmann/json.hpp>

namespace svp::vision {

struct FoundationColorStagingArtifact {
  ColorObservationRecordPlan records;
  nlohmann::json processor_provenance;
  nlohmann::json manifest;
  ColorFrameSamplingInput sampling_input;
};

[[nodiscard]] nlohmann::json foundation_color_staging_artifact_to_json(
    const FoundationColorStagingArtifact& artifact);

// Build a staging artifact from real decoded frames using ffmpeg.
//
// Throws std::runtime_error naming the source and the cause when no sampled
// frame could be read: the video does not decode, or it has no frame at or
// after any sampled time (a one-frame clip).  The timeline and color sections
// describe decoded frames and are required (RC2 sections 12 and 16B.1), and a builder that cannot
// produce a required section must fail (RC2 section 20).
[[nodiscard]] FoundationColorStagingArtifact build_real_frame_color_staging_artifact(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    FrameCatalog* frame_catalog = nullptr,
    FrameProgressCallback on_progress = {});

}  // namespace svp::vision
