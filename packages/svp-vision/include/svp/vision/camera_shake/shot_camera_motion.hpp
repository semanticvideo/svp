#pragma once

// A shot's dominant camera motion (RC2 §12.2 `dominant_motion`), from the
// intentional paths (camera_path.hpp) of its measured stretches under
// camera_shake_policy.hpp: the motion whose deliberate moves carry the
// picture farthest, or static when the camera makes no move.

#include "svp/vision/camera_shake/camera_path.hpp"

#include <array>
#include <optional>
#include <span>
#include <string_view>

namespace svp::vision::camera_shake {

enum class CameraMotion { static_camera, pan, tilt, zoom_in, zoom_out, roll };

inline constexpr std::array<std::string_view, 6> kCameraMotionNames{
    "static", "pan", "tilt", "zoom_in", "zoom_out", "roll"};

[[nodiscard]] constexpr std::string_view camera_motion_name(CameraMotion motion) {
  return kCameraMotionNames[static_cast<std::size_t>(motion)];
}

// Empty when the shot has no measured stretch.
[[nodiscard]] std::optional<CameraMotion> dominant_motion(std::span<const CameraPath* const> paths,
                                                          PictureAngles angles);

}  // namespace svp::vision::camera_shake
