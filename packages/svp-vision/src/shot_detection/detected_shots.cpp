#include "svp/vision/shot_detection/detected_shots.hpp"

namespace svp::vision::shot_detection {
namespace {

// The frame a shot starts at, and the transition into it (none for the first).
struct ShotStart {
  std::size_t frame = 0;
  const Transition* via = nullptr;
};

}  // namespace

double black_frame_ratio(const DetectedShot& shot) {
  if (shot.scanned_frames == 0) return 0.0;
  return static_cast<double>(shot.dark_frames) / static_cast<double>(shot.scanned_frames);
}

std::vector<DetectedShot> make_shots(const std::vector<Transition>& boundaries,
                                     const std::vector<std::optional<std::int64_t>>& frame_pts_us,
                                     const std::vector<bool>& dark_frames,
                                     std::int64_t duration_us) {
  const std::size_t frames = frame_pts_us.size();
  const auto usable = [&](std::size_t frame) {
    return frame_pts_us[frame].has_value() && *frame_pts_us[frame] < duration_us;
  };

  std::vector<ShotStart> starts;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    if (usable(frame)) {
      starts.push_back({frame, nullptr});
      break;
    }
  }
  if (starts.empty()) return {};

  for (std::size_t i = 0; i < boundaries.size(); ++i) {
    const std::size_t limit = i + 1 < boundaries.size() ? boundaries[i + 1].boundary : frames;
    for (std::size_t frame = boundaries[i].boundary; frame < limit; ++frame) {
      if (!usable(frame)) continue;
      const ShotStart& previous = starts.back();
      if (frame > previous.frame && *frame_pts_us[frame] > *frame_pts_us[previous.frame]) {
        starts.push_back({frame, &boundaries[i]});
      }
      break;
    }
  }

  std::vector<DetectedShot> shots;
  shots.reserve(starts.size());
  for (std::size_t k = 0; k < starts.size(); ++k) {
    const bool first = k == 0;
    const bool last = k + 1 == starts.size();
    const std::size_t start = starts[k].frame;
    const std::size_t scanned_from = first ? 0 : start;
    const std::size_t scanned_to = last ? frames : starts[k + 1].frame;

    DetectedShot shot;
    shot.first_frame = start;
    shot.first_frame_us = *frame_pts_us[start];
    shot.start_us = first ? 0 : shot.first_frame_us;
    shot.end_us = last ? duration_us : *frame_pts_us[starts[k + 1].frame];
    shot.last_frame = start;
    shot.last_frame_us = shot.first_frame_us;
    for (std::size_t frame = start + 1; frame < scanned_to; ++frame) {
      if (!usable(frame)) continue;
      const std::int64_t pts = *frame_pts_us[frame];
      if (pts >= shot.first_frame_us && pts < shot.end_us) {
        shot.last_frame = frame;
        shot.last_frame_us = pts;
      }
    }
    shot.cut_in = first ? CutType::source_start : starts[k].via->in;
    shot.cut_out = last ? CutType::source_end : starts[k + 1].via->out;
    shot.visual_change_score = first ? 0.0 : starts[k].via->change;
    shot.scanned_frames = scanned_to - scanned_from;
    for (std::size_t frame = scanned_from; frame < scanned_to; ++frame) {
      if (dark_frames[frame]) ++shot.dark_frames;
    }
    shots.push_back(shot);
  }
  return shots;
}

}  // namespace svp::vision::shot_detection
