#pragma once

// The package records of a picture health analysis (RC2 §10.8): one
// media/video/picture_health.jsonl record per span, the
// media/video/picture_health_summary.json summary, and the processor record.

#include "svp/vision/picture_health/picture_health_analysis.hpp"

#include <nlohmann/json.hpp>

#include <string_view>
#include <vector>

namespace svp::vision::picture_health {

[[nodiscard]] std::vector<nlohmann::json> picture_health_records(
    const PictureHealthResult& result, std::string_view target_id);

[[nodiscard]] nlohmann::json picture_health_summary(const PictureHealthResult& result,
                                                    std::string_view target_id);

// The record for provenance/processors.jsonl. `input_ref` names the scanned
// media, `task_id` the build task that ran the scan.
[[nodiscard]] nlohmann::json picture_health_processor_record(const PictureHealthResult& result,
                                                             std::string_view input_ref,
                                                             std::string_view task_id);

}  // namespace svp::vision::picture_health
