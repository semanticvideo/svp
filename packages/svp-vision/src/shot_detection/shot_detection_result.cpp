#include "svp/vision/shot_detection/shot_detection_result.hpp"

#include <stdexcept>
#include <string>

namespace svp::vision::shot_detection {
namespace {

CutType cut_type_at(const nlohmann::json& value, const char* key) {
  const auto type = cut_type_from_name(value.at(key).get<std::string>());
  if (!type) throw std::invalid_argument(std::string("unknown cut type in ") + key);
  return *type;
}

nlohmann::json counts_to_json(const SourceFrameCounts& counts) {
  return {{"adaptive_window", counts.adaptive_window},
          {"max_run", counts.max_run},
          {"fade_min", counts.fade_min},
          {"max_black_transition", counts.max_black_transition},
          {"blend_windows", counts.blend_windows},
          {"min_shot", counts.min_shot},
          {"longest_fade", counts.longest_fade},
          {"kept_frames", counts.kept_frames}};
}

}  // namespace

nlohmann::json shot_detection_to_json(const ShotDetectionResult& result) {
  nlohmann::json shots = nlohmann::json::array();
  for (const DetectedShot& shot : result.shots) {
    nlohmann::json entry = {{"first_frame", shot.first_frame},
                     {"last_frame", shot.last_frame},
                     {"first_frame_us", shot.first_frame_us},
                     {"last_frame_us", shot.last_frame_us},
                     {"start_us", shot.start_us},
                     {"end_us", shot.end_us},
                     {"cut_in", cut_type_name(shot.cut_in)},
                     {"cut_out", cut_type_name(shot.cut_out)},
                     {"visual_change_score", shot.visual_change_score},
                     {"scanned_frames", shot.scanned_frames},
                     {"dark_frames", shot.dark_frames}};
    if (shot.dominant_motion) entry["dominant_motion"] = *shot.dominant_motion;
    shots.push_back(std::move(entry));
  }
  return {{"shots", std::move(shots)},
          {"frame_rate_stated", result.frame_rate_stated},
          {"frame_counts", counts_to_json(result.counts)},
          {"scan_coverage", result.scan_coverage}};
}

ShotDetectionResult shot_detection_from_json(const nlohmann::json& value) {
  ShotDetectionResult result;
  for (const nlohmann::json& shot : value.at("shots")) {
    result.shots.push_back({.first_frame = shot.at("first_frame").get<std::size_t>(),
                            .last_frame = shot.at("last_frame").get<std::size_t>(),
                            .first_frame_us = shot.at("first_frame_us").get<std::int64_t>(),
                            .last_frame_us = shot.at("last_frame_us").get<std::int64_t>(),
                            .start_us = shot.at("start_us").get<std::int64_t>(),
                            .end_us = shot.at("end_us").get<std::int64_t>(),
                            .cut_in = cut_type_at(shot, "cut_in"),
                            .cut_out = cut_type_at(shot, "cut_out"),
                            .visual_change_score = shot.at("visual_change_score").get<double>(),
                            .scanned_frames = shot.at("scanned_frames").get<std::size_t>(),
                            .dark_frames = shot.at("dark_frames").get<std::size_t>()});
    if (shot.contains("dominant_motion")) {
      result.shots.back().dominant_motion = shot.at("dominant_motion").get<std::string>();
    }
  }
  result.frame_rate_stated = value.at("frame_rate_stated").get<bool>();
  const nlohmann::json& counts = value.at("frame_counts");
  result.counts.adaptive_window = counts.at("adaptive_window").get<std::size_t>();
  result.counts.max_run = counts.at("max_run").get<std::size_t>();
  result.counts.fade_min = counts.at("fade_min").get<std::size_t>();
  result.counts.max_black_transition = counts.at("max_black_transition").get<std::size_t>();
  result.counts.blend_windows =
      counts.at("blend_windows").get<decltype(result.counts.blend_windows)>();
  result.counts.min_shot = counts.at("min_shot").get<std::size_t>();
  result.counts.longest_fade = counts.at("longest_fade").get<std::size_t>();
  result.counts.kept_frames = counts.at("kept_frames").get<std::size_t>();
  result.scan_coverage = value.at("scan_coverage");
  return result;
}

nlohmann::json shot_detection_parameters(const ShotDetectionResult& result) {
  return {{"policy", policy_to_json()},
          {"frame_rate_basis", result.frame_rate_stated ? "source_nominal_frame_rate"
                                                        : "reference_frame_rate"},
          {"frame_counts", counts_to_json(result.counts)},
          {"scan", result.scan_coverage}};
}

}  // namespace svp::vision::shot_detection
