#pragma once

// The camera's path over one stretch of frames, split into its intentional
// path and jitter (camera_shake_policy.hpp). A stretch is a run of
// consecutive scanned frames of one shot that are timed, in time order, and
// neither black nor inside a transition, so the picture in it is one
// continuous view.

#include "svp/vision/camera_shake/frame_motion.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace svp::vision::camera_shake {

// Scan frames [first_frame, last_frame].
struct Stretch {
  std::size_t first_frame = 0;
  std::size_t last_frame = 0;
};

struct CameraPath {
  Stretch stretch;
  // Presentation time of each frame of the stretch, microseconds.
  std::vector<std::int64_t> times_us;
  // Frame pairs of the stretch whose motion was measured; the others take
  // their motion from the measured pairs on either side.
  std::vector<bool> pair_measured;
  // Per frame: the path (picture centre as fractions of the width and
  // height, log scale, rotation in radians) and its intentional path.
  std::vector<double> x;
  std::vector<double> y;
  std::vector<double> log_scale;
  std::vector<double> rotation;
  std::vector<double> smooth_x;
  std::vector<double> smooth_y;
  std::vector<double> smooth_log_scale;
  std::vector<double> smooth_rotation;
  // Per frame: the jitter of the centre in arc minutes along each axis, and
  // the root-mean-square jitter over the jitter window centred on the
  // frame.
  std::vector<double> jitter_x_arcmin;
  std::vector<double> jitter_y_arcmin;
  std::vector<double> window_rms_arcmin;
};

// Arc minutes of a shift by a whole picture width and height, in the
// viewing geometry of camera_shake_policy.hpp.
struct PictureAngles {
  double width_arcmin = 0.0;
  double height_arcmin = 0.0;
};
[[nodiscard]] PictureAngles picture_angles(double display_aspect_ratio);

// `motions[i]` is the motion from scan frame i - 1 to frame i, and
// `frame_pts_us[i]` frame i's presentation time, which every frame of the
// stretch has, rising. Empty when the stretch is shorter than
// kMinimumStretchUs or none of its frame pairs was measured.
[[nodiscard]] std::optional<CameraPath> camera_path(
    std::span<const FrameMotion> motions,
    std::span<const std::optional<std::int64_t>> frame_pts_us, Stretch stretch,
    PictureAngles angles);

}  // namespace svp::vision::camera_shake
