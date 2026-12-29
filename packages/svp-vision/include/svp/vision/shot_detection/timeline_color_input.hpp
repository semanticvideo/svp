#pragma once

// What the color observations of the timeline read (RC2 §16B.1): every
// decoded frame on its own, each shot over its first and last frames, and
// each scene over the first and last frames of its shots.

#include "svp/vision/color_frame_sampling.hpp"
#include "svp/vision/shot_detection/shot_frames.hpp"
#include "svp/vision/shot_detection/shot_scenes.hpp"

#include <vector>

namespace svp::vision::shot_detection {

// `frames` are the color samples and the shot boundary frames; a frame both
// stages decoded appears once. Every range reads all of its frames.
[[nodiscard]] ColorFrameSamplingInput timeline_color_input(
    std::vector<ColorRasterFrame> frames, const std::vector<TimelineShot>& shots,
    const std::vector<TimelineScene>& scenes);

}  // namespace svp::vision::shot_detection
