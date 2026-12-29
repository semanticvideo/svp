#pragma once

// Shots from shot boundaries and the scan's frame times (RC2 §12.2): they
// cover the source from 0 to its duration without gaps, each from the
// presentation time of its first frame to that of the next shot's.

#include "svp/vision/shot_detection/transition.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace svp::vision::shot_detection {

struct DetectedShot {
  // Scan frame indexes of the shot's first and last timed frames.
  std::size_t first_frame = 0;
  std::size_t last_frame = 0;
  // Their presentation times, microseconds from the primary presentation start.
  std::int64_t first_frame_us = 0;
  std::int64_t last_frame_us = 0;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  CutType cut_in = CutType::source_start;
  CutType cut_out = CutType::source_end;
  // Content change across the incoming transition; 0 for the first shot.
  double visual_change_score = 0.0;
  // The shot's scanned frames, and how many of them are dark.
  std::size_t scanned_frames = 0;
  std::size_t dark_frames = 0;
  // The camera's dominant motion over the shot (camera_shake/
  // shot_camera_motion.hpp); empty when it was not measured.
  std::optional<std::string> dominant_motion;
};

// Share of the shot's scanned frames that are dark; 0 when none was scanned.
[[nodiscard]] double black_frame_ratio(const DetectedShot& shot);

// A boundary moves to the first timed frame at or after it, and is dropped
// when that frame is not before the next boundary, does not come after the
// shot before it, or is at or past `duration_us`. Empty when no scanned frame
// is timed before `duration_us`.
[[nodiscard]] std::vector<DetectedShot> make_shots(
    const std::vector<Transition>& boundaries,
    const std::vector<std::optional<std::int64_t>>& frame_pts_us,
    const std::vector<bool>& dark_frames, std::int64_t duration_us);

}  // namespace svp::vision::shot_detection
