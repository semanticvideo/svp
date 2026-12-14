#pragma once

#include "calibration_store.hpp"
#include "svp/progress/measurement_log.hpp"
#include <nlohmann/json.hpp>

namespace svp::builder::workers {

inline void measure_calibration(const std::string& name, std::string_view type,
                                const CalibrationConditions& wanted, bool hit,
                                std::size_t slots) noexcept {
  if (!svp::progress::capacity_measurement_enabled()) return;
  try {
    svp::progress::measurement_log("capacity", nlohmann::json{
        {"wall_us", svp::progress::measurement_wall_us()}, {"owner", name},
        {"type", type}, {"hit", hit}, {"slots", slots}, {"runtime", wanted.runtime_id},
        {"os_build", wanted.os.build}, {"os_version", wanted.os.product_version},
        {"cpu", wanted.cpu_brand}, {"threads", wanted.logical_cpus},
        {"memory", wanted.physical_memory_bytes}, {"parameters", wanted.parameters_blake3},
        {"models", wanted.model_bundles}}.dump());
  } catch (...) { /* Diagnostics must never invalidate a calibration. */ }
}

}  // namespace svp::builder::workers
