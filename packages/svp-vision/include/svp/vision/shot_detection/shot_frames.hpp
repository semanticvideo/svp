#pragma once

// Shots named by the frames that show them (RC2 §12.2 start_frame_id and
// end_frame_id). Each shot's first and last frames are decoded at their own
// presentation times, so the frame records they name show exactly those
// source frames.

#include "svp/vision/color_frame_sampling.hpp"
#include "svp/vision/shot_detection/detected_shots.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace svp::vision::shot_detection {

struct TimelineShot {
  std::string id;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  std::string start_frame_id;
  std::string end_frame_id;
  CutType cut_in = CutType::source_start;
  CutType cut_out = CutType::source_end;
  // Empty when the shot was not measured: no detected shot, so one shot
  // stands for the whole source.
  std::optional<double> visual_change_score;
  std::optional<double> black_frame_ratio;
  // Empty when the camera's motion was not measured.
  std::optional<std::string> dominant_motion;
};

// The times to decode: every shot's first and last frame, ascending, without
// repeats.
[[nodiscard]] std::vector<std::int64_t> shot_boundary_timestamps(
    const std::vector<DetectedShot>& shots);

// Names each shot by the decoded frames at its first and last frame times.
// When one of them was not decoded, the earliest or latest frame decoded
// between them stands in; a shot with no such frame joins the shot before it
// (the first shot joins the next), so the shots still cover the source. With
// no detected shot, one unmeasured shot covers [0, duration_us) and names the
// first and last decoded frames. `frames` are decoded frames in any order,
// each at the time it was asked for. Throws std::invalid_argument when no
// frame is given.
[[nodiscard]] std::vector<TimelineShot> name_shot_frames(
    const std::vector<DetectedShot>& shots, const std::vector<ColorRasterFrame>& frames,
    std::int64_t duration_us);

}  // namespace svp::vision::shot_detection
