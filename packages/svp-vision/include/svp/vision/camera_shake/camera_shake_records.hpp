#pragma once

// The package records of a camera shake analysis (RC2 §10.9): one
// media/video/camera_shake.jsonl record per span, the
// media/video/camera_shake_summary.json summary, and the processor record.

#include "svp/vision/camera_shake/camera_shake_analysis.hpp"

#include <nlohmann/json.hpp>

#include <string_view>
#include <vector>

namespace svp::vision::camera_shake {

[[nodiscard]] std::vector<nlohmann::json> camera_shake_records(const CameraShakeResult& result,
                                                               std::string_view target_id);

[[nodiscard]] nlohmann::json camera_shake_summary(const CameraShakeResult& result,
                                                  std::string_view target_id);

// The record for provenance/processors.jsonl. `input_ref` names the scanned
// media, `task_id` the build task that ran the scan.
[[nodiscard]] nlohmann::json camera_shake_processor_record(const CameraShakeResult& result,
                                                           std::string_view input_ref,
                                                           std::string_view task_id);

}  // namespace svp::vision::camera_shake
