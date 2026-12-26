#include "svp/vision/camera_shake/shot_camera_motion.hpp"

#include "svp/vision/camera_shake/camera_shake_policy.hpp"

#include <cmath>

namespace svp::vision::camera_shake {
namespace {

constexpr double kMicrosecondsPerSecond = 1'000'000.0;

}  // namespace

std::optional<CameraMotion> dominant_motion(std::span<const CameraPath* const> paths,
                                            PictureAngles angles) {
  // How far the intentional path carried the picture over the measured
  // stretches, signed, along each motion; zoom and roll by how far they move
  // the middle of a side edge, half a picture width from the centre.
  double pan = 0.0;
  double tilt = 0.0;
  double zoom = 0.0;
  double roll = 0.0;
  std::int64_t duration_us = 0;
  for (const CameraPath* path : paths) {
    pan += (path->smooth_x.back() - path->smooth_x.front()) * angles.width_arcmin;
    tilt += (path->smooth_y.back() - path->smooth_y.front()) * angles.height_arcmin;
    zoom += (path->smooth_log_scale.back() - path->smooth_log_scale.front()) *
            angles.width_arcmin / 2.0;
    roll += (path->smooth_rotation.back() - path->smooth_rotation.front()) *
            angles.width_arcmin / 2.0;
    duration_us += path->times_us.back() - path->times_us.front();
  }
  if (paths.empty() || duration_us <= 0) return std::nullopt;

  const double seconds = static_cast<double>(duration_us) / kMicrosecondsPerSecond;
  CameraMotion fastest = CameraMotion::static_camera;
  double speed = kDeliberateMotionArcminPerSecond;
  const auto consider = [&](CameraMotion motion, double distance) {
    const double value = std::abs(distance) / seconds;
    if (value >= speed) {
      speed = value;
      fastest = motion;
    }
  };
  consider(CameraMotion::pan, pan);
  consider(CameraMotion::tilt, tilt);
  consider(zoom > 0.0 ? CameraMotion::zoom_in : CameraMotion::zoom_out, zoom);
  consider(CameraMotion::roll, roll);
  return fastest;
}

}  // namespace svp::vision::camera_shake
