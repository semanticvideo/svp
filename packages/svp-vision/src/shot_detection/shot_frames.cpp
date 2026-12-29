#include "svp/vision/shot_detection/shot_frames.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace svp::vision::shot_detection {
namespace {

std::string shot_id(std::size_t index) {
  std::ostringstream id;
  id << "shot_" << std::setw(6) << std::setfill('0') << (index + 1);
  return id.str();
}

// Decoded frames ordered by the time each was asked for.
std::vector<const ColorRasterFrame*> by_time(const std::vector<ColorRasterFrame>& frames) {
  std::vector<const ColorRasterFrame*> ordered;
  ordered.reserve(frames.size());
  for (const ColorRasterFrame& frame : frames) ordered.push_back(&frame);
  std::stable_sort(ordered.begin(), ordered.end(),
                   [](const ColorRasterFrame* a, const ColorRasterFrame* b) {
                     return a->timestamp_us < b->timestamp_us;
                   });
  return ordered;
}

// The earliest and latest frames asked for between the shot's first and last
// frame times: its own first and last frames when they were decoded. Every
// frame there shows a source frame of the shot, because a decode at a time
// shows the first frame at or after it.
struct ShotFrames {
  const ColorRasterFrame* first = nullptr;
  const ColorRasterFrame* last = nullptr;
};

ShotFrames frames_of(const DetectedShot& shot, const std::vector<const ColorRasterFrame*>& ordered) {
  ShotFrames found;
  for (const ColorRasterFrame* frame : ordered) {
    if (frame->timestamp_us < shot.first_frame_us) continue;
    if (frame->timestamp_us > shot.last_frame_us) break;
    if (found.first == nullptr) found.first = frame;
    found.last = frame;
  }
  return found;
}

// A shot and the frames that name it, before shots with no frame are joined.
struct NamedShot {
  DetectedShot shot;
  ShotFrames frames;
};

void join(NamedShot& into, const NamedShot& from) {
  const bool from_later = from.shot.start_us > into.shot.start_us;
  if (from_later) {
    into.shot.end_us = from.shot.end_us;
    into.shot.cut_out = from.shot.cut_out;
  } else {
    into.shot.start_us = from.shot.start_us;
    into.shot.cut_in = from.shot.cut_in;
    into.shot.visual_change_score = from.shot.visual_change_score;
  }
  into.shot.scanned_frames += from.shot.scanned_frames;
  into.shot.dark_frames += from.shot.dark_frames;
}

TimelineShot whole_source_shot(const std::vector<const ColorRasterFrame*>& ordered,
                               std::int64_t duration_us) {
  TimelineShot shot;
  shot.id = shot_id(0);
  shot.end_us = duration_us;
  shot.start_frame_id = ordered.front()->frame_id;
  shot.end_frame_id = ordered.back()->frame_id;
  return shot;
}

}  // namespace

std::vector<std::int64_t> shot_boundary_timestamps(const std::vector<DetectedShot>& shots) {
  std::vector<std::int64_t> timestamps;
  timestamps.reserve(shots.size() * 2);
  for (const DetectedShot& shot : shots) {
    timestamps.push_back(shot.first_frame_us);
    timestamps.push_back(shot.last_frame_us);
  }
  std::sort(timestamps.begin(), timestamps.end());
  timestamps.erase(std::unique(timestamps.begin(), timestamps.end()), timestamps.end());
  return timestamps;
}

std::vector<TimelineShot> name_shot_frames(const std::vector<DetectedShot>& shots,
                                           const std::vector<ColorRasterFrame>& frames,
                                           std::int64_t duration_us) {
  if (frames.empty()) {
    throw std::invalid_argument("shots need at least one decoded frame to name");
  }
  const std::vector<const ColorRasterFrame*> ordered = by_time(frames);

  std::vector<NamedShot> named;
  for (const DetectedShot& shot : shots) {
    NamedShot current{shot, frames_of(shot, ordered)};
    if (current.frames.first != nullptr) {
      named.push_back(current);
    } else if (!named.empty()) {
      join(named.back(), current);
    } else {
      named.push_back(current);  // joins the next shot that has a frame
    }
    if (named.size() >= 2 && named.front().frames.first == nullptr) {
      NamedShot first = named.front();
      named.erase(named.begin());
      join(named.front(), first);
    }
  }
  if (named.empty() || named.front().frames.first == nullptr) {
    return {whole_source_shot(ordered, duration_us)};
  }

  std::vector<TimelineShot> timeline;
  timeline.reserve(named.size());
  for (const NamedShot& entry : named) {
    TimelineShot shot;
    shot.id = shot_id(timeline.size());
    shot.start_us = entry.shot.start_us;
    shot.end_us = entry.shot.end_us;
    shot.start_frame_id = entry.frames.first->frame_id;
    shot.end_frame_id = entry.frames.last->frame_id;
    shot.cut_in = entry.shot.cut_in;
    shot.cut_out = entry.shot.cut_out;
    shot.visual_change_score = entry.shot.visual_change_score;
    shot.black_frame_ratio = black_frame_ratio(entry.shot);
    shot.dominant_motion = entry.shot.dominant_motion;
    timeline.push_back(std::move(shot));
  }
  return timeline;
}

}  // namespace svp::vision::shot_detection
