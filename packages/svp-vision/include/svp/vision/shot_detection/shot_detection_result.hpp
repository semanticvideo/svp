#pragma once

// What shot detection hands on: the shots, and how they were measured. It
// crosses from the scan task to the timeline task as JSON.

#include "svp/vision/shot_detection/detected_shots.hpp"
#include "svp/vision/shot_detection/shot_detection_policy.hpp"

#include <nlohmann/json.hpp>

#include <vector>

namespace svp::vision::shot_detection {

struct ShotDetectionResult {
  std::vector<DetectedShot> shots;
  // False when the source states no frame rate and the policy's frame counts
  // were applied at kReferenceFrameRate.
  bool frame_rate_stated = false;
  SourceFrameCounts counts;
  // The scan the shots were found in (scan_coverage.hpp).
  nlohmann::json scan_coverage = nlohmann::json::object();
};

[[nodiscard]] nlohmann::json shot_detection_to_json(const ShotDetectionResult& result);
// Strict inverse. Throws std::invalid_argument or nlohmann::json::exception.
[[nodiscard]] ShotDetectionResult shot_detection_from_json(const nlohmann::json& value);

// The detection's provenance: its policy, the frame counts it applied, and the
// scan it read.
[[nodiscard]] nlohmann::json shot_detection_parameters(const ShotDetectionResult& result);

}  // namespace svp::vision::shot_detection
