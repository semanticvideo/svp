#pragma once

// Scenes as runs of consecutive shots (RC2 §12.3), grouped by the color
// distribution of each shot's first frame (scene_segmentation.hpp). This is a
// color grouping, not a reading of story or place.

#include "svp/vision/color_frame_sampling.hpp"
#include "svp/vision/shot_detection/shot_frames.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace svp::vision::shot_detection {

// How scenes are grouped, for provenance.
inline constexpr const char* kSceneGroupingMethod = "shot_first_frame_color_distribution_change";

struct TimelineScene {
  std::string id;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  // Indexes into the shots the scenes were grouped from, ascending.
  std::vector<std::size_t> shots;
  // 1 minus the mean color coverage distance between the first frames of
  // consecutive shots in the scene, scaled to [0, 1]; 1 for a one-shot scene.
  double visual_continuity_score = 1.0;
};

// Every shot falls in exactly one scene. `frames` hold each shot's
// start_frame_id. Throws std::invalid_argument when one is missing.
[[nodiscard]] std::vector<TimelineScene> group_shots_into_scenes(
    const std::vector<TimelineShot>& shots, const std::vector<ColorRasterFrame>& frames);

}  // namespace svp::vision::shot_detection
