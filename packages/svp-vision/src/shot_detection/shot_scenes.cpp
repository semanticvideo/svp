#include "svp/vision/shot_detection/shot_scenes.hpp"

#include "svp/vision/scene_segmentation.hpp"

#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>

namespace svp::vision::shot_detection {
namespace {

// Scenes are grouped from one frame per shot, so no run of frames is too
// short to stand as its own scene.
constexpr int kMinSceneShots = 1;

std::string scene_id(std::size_t index) {
  std::ostringstream id;
  id << "scene_" << std::setw(6) << std::setfill('0') << (index + 1);
  return id.str();
}

// Each shot's first frame, under a key unique to the shot so two shots that
// name one frame still group separately.
std::vector<ColorRasterFrame> shot_first_frames(const std::vector<TimelineShot>& shots,
                                                const std::vector<ColorRasterFrame>& frames) {
  std::map<std::string, const ColorRasterFrame*> by_id;
  for (const ColorRasterFrame& frame : frames) by_id.emplace(frame.frame_id, &frame);
  std::vector<ColorRasterFrame> firsts;
  firsts.reserve(shots.size());
  for (const TimelineShot& shot : shots) {
    const auto found = by_id.find(shot.start_frame_id);
    if (found == by_id.end()) {
      throw std::invalid_argument("scene grouping has no frame " + shot.start_frame_id +
                                  " for " + shot.id);
    }
    ColorRasterFrame first = *found->second;
    first.frame_id = shot.id;
    first.timestamp_us = shot.start_us;
    firsts.push_back(std::move(first));
  }
  return firsts;
}

double continuity(const std::vector<std::size_t>& members,
                  const std::vector<ColorRasterFrame>& firsts) {
  if (members.size() < 2) return 1.0;
  double distance = 0.0;
  for (std::size_t k = 1; k < members.size(); ++k) {
    distance += color_coverage_distance(firsts[members[k - 1]], firsts[members[k]]);
  }
  const double mean = distance / static_cast<double>(members.size() - 1);
  return 1.0 - mean / kMaxColorCoverageDistance;
}

}  // namespace

std::vector<TimelineScene> group_shots_into_scenes(const std::vector<TimelineShot>& shots,
                                                   const std::vector<ColorRasterFrame>& frames) {
  if (shots.empty()) return {};
  const std::vector<ColorRasterFrame> firsts = shot_first_frames(shots, frames);
  std::map<std::string, std::size_t> shot_index;
  for (std::size_t i = 0; i < shots.size(); ++i) shot_index.emplace(shots[i].id, i);

  const SceneSegmentationResult segments =
      segment_frames_by_color_change(firsts, kMinSceneShots);
  std::vector<TimelineScene> scenes;
  scenes.reserve(segments.scenes.size());
  for (const SceneSegment& segment : segments.scenes) {
    TimelineScene scene;
    scene.id = scene_id(scenes.size());
    for (const std::string& member : segment.frame_ids) {
      scene.shots.push_back(shot_index.at(member));
    }
    scene.start_us = shots[scene.shots.front()].start_us;
    scene.end_us = shots[scene.shots.back()].end_us;
    scene.visual_continuity_score = continuity(scene.shots, firsts);
    scenes.push_back(std::move(scene));
  }
  return scenes;
}

}  // namespace svp::vision::shot_detection
