#include "svp/vision/camera_shake/shot_camera_motion.hpp"

#include "svp/vision/camera_shake/camera_shake_policy.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace svp::vision::camera_shake {
namespace {

constexpr double kMicrosecondsPerSecond = 1'000'000.0;
constexpr std::size_t kMotions = kCameraMotionNames.size();

// The speed of `position` (arc minutes) at each frame, in arc minutes a
// second: from the frames on either side, or the one neighbour at an end.
std::vector<double> speeds(const std::vector<double>& position,
                           const std::vector<std::int64_t>& times) {
  std::vector<double> speed(position.size(), 0.0);
  for (std::size_t i = 0; i < position.size(); ++i) {
    const std::size_t before = i == 0 ? 0 : i - 1;
    const std::size_t after = i + 1 < position.size() ? i + 1 : i;
    const auto elapsed_us = static_cast<double>(times[after] - times[before]);
    if (elapsed_us > 0.0) {
      speed[i] = (position[after] - position[before]) * kMicrosecondsPerSecond / elapsed_us;
    }
  }
  return speed;
}

// Adds to `travel` how far the moves of one motion carry the picture: runs
// of frames at deliberate speed in one direction, held for at least
// kMinimumMoveUs. `forward` and `backward` are the motions credited with a
// move in each direction.
void add_moves(const std::vector<double>& position, const std::vector<std::int64_t>& times,
               CameraMotion forward, CameraMotion backward,
               std::array<double, kMotions>& travel) {
  const std::vector<double> speed = speeds(position, times);
  const auto direction = [&](std::size_t i) {
    if (speed[i] >= kDeliberateMotionArcminPerSecond) return 1;
    if (speed[i] <= -kDeliberateMotionArcminPerSecond) return -1;
    return 0;
  };
  std::size_t from = 0;
  for (std::size_t i = 1; i <= speed.size(); ++i) {
    if (i < speed.size() && direction(i) == direction(from)) continue;
    const int run = direction(from);
    if (run != 0 && times[i - 1] - times[from] >= kMinimumMoveUs) {
      const CameraMotion motion = run > 0 ? forward : backward;
      travel[static_cast<std::size_t>(motion)] += std::abs(position[i - 1] - position[from]);
    }
    from = i;
  }
}

std::vector<double> scaled(const std::vector<double>& values, double arcmin) {
  std::vector<double> out(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) out[i] = values[i] * arcmin;
  return out;
}

}  // namespace

std::optional<CameraMotion> dominant_motion(std::span<const CameraPath* const> paths,
                                            PictureAngles angles) {
  if (paths.empty()) return std::nullopt;
  // Zoom and roll move the middle of a side edge, half a picture width from
  // the centre, by the log scale or the angle times that distance.
  const double edge_arcmin = angles.width_arcmin / 2.0;
  std::array<double, kMotions> travel{};
  for (const CameraPath* path : paths) {
    const std::vector<std::int64_t>& times = path->times_us;
    add_moves(scaled(path->smooth_x, angles.width_arcmin), times, CameraMotion::pan,
              CameraMotion::pan, travel);
    add_moves(scaled(path->smooth_y, angles.height_arcmin), times, CameraMotion::tilt,
              CameraMotion::tilt, travel);
    add_moves(scaled(path->smooth_log_scale, edge_arcmin), times, CameraMotion::zoom_in,
              CameraMotion::zoom_out, travel);
    add_moves(scaled(path->smooth_rotation, edge_arcmin), times, CameraMotion::roll,
              CameraMotion::roll, travel);
  }
  // A zoom's two directions are one motion, as a pan's are, so a zoom in and
  // back out counts all its travel; it is named by the direction that
  // carried the picture farther, zoom_in when they are even.
  const auto share = [&](CameraMotion motion) { return travel[static_cast<std::size_t>(motion)]; };
  const CameraMotion zoom =
      share(CameraMotion::zoom_out) > share(CameraMotion::zoom_in) ? CameraMotion::zoom_out
                                                                    : CameraMotion::zoom_in;
  const std::array<std::pair<CameraMotion, double>, 4> motions{{
      {CameraMotion::pan, share(CameraMotion::pan)},
      {CameraMotion::tilt, share(CameraMotion::tilt)},
      {zoom, share(CameraMotion::zoom_in) + share(CameraMotion::zoom_out)},
      {CameraMotion::roll, share(CameraMotion::roll)},
  }};
  CameraMotion dominant = CameraMotion::static_camera;
  double farthest = 0.0;
  for (const auto& [motion, distance] : motions) {
    if (distance > farthest) {
      dominant = motion;
      farthest = distance;
    }
  }
  return dominant;
}

}  // namespace svp::vision::camera_shake
