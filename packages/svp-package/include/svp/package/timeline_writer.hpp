#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <filesystem>

namespace svp::media { struct MediaIngestPlan; }
namespace svp::vision { struct FoundationColorStagingArtifact; class FrameCatalog; }

namespace svp::package {

struct TimelineWriteSummary {
  bool frames_written = false;
  bool shots_written = false;
  bool scenes_written = false;
  std::size_t frame_count = 0;
  std::size_t shot_count = 0;
  std::size_t scene_count = 0;
  // The timeline generator's processor record (RC2 §18.1). The caller stages
  // it; this writer does not touch provenance/processors.jsonl.
  nlohmann::json processor = nlohmann::json::object();
};

/**
 * Writes honest, source-derived timeline artifacts to staging:
 * - timeline/frames.jsonl
 * - timeline/shots.jsonl
 * - timeline/scenes.jsonl
 *
 * It uses the ColorFrameSamplingInput embedded in the FoundationColorStagingArtifact
 * to prevent double-decoding video frames.
 *
 * Returns the timeline generator's processor record in the summary.
 */
[[nodiscard]] TimelineWriteSummary write_timeline_artifacts(
    const std::filesystem::path& staging_dir,
    const svp::media::MediaIngestPlan& plan,
    const svp::vision::FoundationColorStagingArtifact& color_artifact);

/**
 * Rewrites timeline/frames.jsonl with the complete set of frame IDs from
 * the FrameCatalog.  After all pipeline stages have decoded frames and
 * registered them with the catalog, this function overwrites the initial
 * frames.jsonl (which only contained color-sampled frames) with the full
 * catalog so that every frame ID referenced by OCR, depth, masks, entities,
 * and relationships is present in the timeline. Every record also states the
 * source frames behind it (frame_source_identity.hpp).
 *
 * Returns the number of frames written.
 */
[[nodiscard]] std::size_t rewrite_frames_jsonl(
    const std::filesystem::path& staging_dir,
    const svp::media::MediaIngestPlan& plan,
    const svp::vision::FrameCatalog& frame_catalog);

} // namespace svp::package
