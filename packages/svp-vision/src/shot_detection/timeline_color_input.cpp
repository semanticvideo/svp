#include "svp/vision/shot_detection/timeline_color_input.hpp"

#include <algorithm>
#include <set>
#include <string>

namespace svp::vision::shot_detection {
namespace {

void add_unique(std::vector<std::string>& ids, const std::string& id) {
  if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
}

}  // namespace

ColorFrameSamplingInput timeline_color_input(std::vector<ColorRasterFrame> frames,
                                             const std::vector<TimelineShot>& shots,
                                             const std::vector<TimelineScene>& scenes) {
  ColorFrameSamplingInput input;
  std::set<std::string> seen;
  for (ColorRasterFrame& frame : frames) {
    if (!seen.insert(frame.frame_id).second) continue;
    // A range reads only its keyframes when it has any
    // (color_frame_sampling.cpp); the decode marks its first frame one, which
    // says nothing about shots.
    frame.keyframe = false;
    input.frames.push_back(std::move(frame));
  }
  std::stable_sort(input.frames.begin(), input.frames.end(),
                   [](const ColorRasterFrame& a, const ColorRasterFrame& b) {
                     return a.timestamp_us < b.timestamp_us;
                   });

  for (const TimelineShot& shot : shots) {
    ColorTimelineRange range{shot.id, shot.start_us, shot.end_us, {}};
    add_unique(range.frame_ids, shot.start_frame_id);
    add_unique(range.frame_ids, shot.end_frame_id);
    input.shots.push_back(std::move(range));
  }
  for (const TimelineScene& scene : scenes) {
    ColorTimelineRange range{scene.id, scene.start_us, scene.end_us, {}};
    for (const std::size_t member : scene.shots) {
      add_unique(range.frame_ids, shots[member].start_frame_id);
      add_unique(range.frame_ids, shots[member].end_frame_id);
    }
    input.scenes.push_back(std::move(range));
  }
  return input;
}

}  // namespace svp::vision::shot_detection
