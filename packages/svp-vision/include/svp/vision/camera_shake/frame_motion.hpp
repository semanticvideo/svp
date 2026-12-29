#pragma once

// The camera's motion between two consecutive frames of the dense scan's
// motion raster (dense_scan_policy.hpp), under camera_shake_policy.hpp:
// points picked on a grid are tracked from one frame to the next, and the
// similarity motion the background's points follow is the camera's.

#include <cstdint>
#include <span>

namespace svp::vision::camera_shake {

// How the picture moved from the earlier frame to the later one.
struct FrameMotion {
  // False when the motion could not be measured (camera_shake_policy.hpp);
  // the other fields are then 0.
  bool measured = false;
  // Shift of the picture's centre, as fractions of the picture's width and
  // height; positive is right and down.
  double shift_x = 0.0;
  double shift_y = 0.0;
  // Natural log of the picture's scale change; positive when it grows.
  double log_scale = 0.0;
  // Rotation of the picture in radians; positive is clockwise on screen.
  double rotation = 0.0;
};

// `earlier` and `later` are motion rasters in row order (kMotionFrameBytes);
// `reference`, when not empty, is the raster background_span_frames() before
// `earlier`, against which the background is chosen.
[[nodiscard]] FrameMotion measure_frame_motion(std::span<const std::uint8_t> earlier,
                                               std::span<const std::uint8_t> later,
                                               std::span<const std::uint8_t> reference = {});

}  // namespace svp::vision::camera_shake
