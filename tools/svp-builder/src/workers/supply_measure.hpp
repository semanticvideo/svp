#pragma once

#include "svp/progress/measurement_log.hpp"

#include <chrono>
#include <optional>
#include <string_view>

#include <nlohmann/json.hpp>

namespace svp::builder::workers {

// Correlate coordinator events with the stage clock and worker logs. Elapsed
// durations within a machine use steady clocks, never cross-host differences.
inline void supply_event(std::string_view phase, std::string_view worker = {},
                         std::optional<std::size_t> hop = {}) {
  if (!svp::progress::measurement_enabled()) return;
  const nlohmann::json row{
      {"phase", phase}, {"worker", worker}, {"hop", hop ? nlohmann::json(*hop) : nullptr},
      {"time", std::chrono::duration<double>(
                   std::chrono::system_clock::now().time_since_epoch()).count()}};
  svp::progress::measurement_log("supply_event", row.dump());
}

}  // namespace svp::builder::workers
