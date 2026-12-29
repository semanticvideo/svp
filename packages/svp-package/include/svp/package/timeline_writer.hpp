#pragma once

#include "svp/vision/color_frame_sampling.hpp"
#include "svp/vision/shot_detection/shot_frames.hpp"
#include "svp/vision/shot_detection/shot_scenes.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <filesystem>
#include <vector>

namespace svp::media { struct MediaIngestPlan; }
namespace svp::vision { class FrameCatalog; }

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

// What the timeline states: the decoded frames it lists, the shots and the
// scenes grouped from them.
struct TimelineRecords {
  const std::vector<svp::vision::ColorRasterFrame>& frames;
  const std::vector<svp::vision::shot_detection::TimelineShot>& shots;
  const std::vector<svp::vision::shot_detection::TimelineScene>& scenes;
  // How the shots were found (shot_detection_parameters), or null when no
  // shot was detected and one shot stands for the whole source.
  const nlohmann::json& shot_detection;
};

/**
 * Writes timeline/frames.jsonl, timeline/shots.jsonl and
 * timeline/scenes.jsonl to staging. A frame record names the shot and the
 * scene whose time range holds the presentation time of the source frame its
 * decode found, or its requested time when that frame is unknown.
 *
 * Returns the timeline generator's processor record in the summary.
 */
[[nodiscard]] TimelineWriteSummary write_timeline_artifacts(
    const std::filesystem::path& staging_dir,
    const svp::media::MediaIngestPlan& plan,
    const TimelineRecords& records);

/**
 * Rewrites timeline/frames.jsonl with the complete set of frame IDs from
 * the FrameCatalog.  After all pipeline stages have decoded frames and
 * registered them with the catalog, this function overwrites the initial
 * frames.jsonl (which only contained the timeline's own frames) with the full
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
