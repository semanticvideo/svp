#pragma once

#include "svp/audio/signal_health_analyzer.hpp"

#include <nlohmann/json_fwd.hpp>

#include <string_view>
#include <vector>

namespace svp::audio {

// The detector policy as signal_health_summary.json and the processor record
// state it (SVP RC2 Section 10.7).
[[nodiscard]] nlohmann::json signal_health_detector_policy_to_json();

// One media/audio/signal_health.jsonl record.
[[nodiscard]] nlohmann::json signal_health_window_record_to_json(
    const SignalHealthWindowRecord& record,
    std::string_view target_id,
    std::string_view processor_id);

// media/audio/signal_health_summary.json.
[[nodiscard]] nlohmann::json signal_health_summary_to_json(
    const std::vector<SignalHealthStreamSummary>& streams,
    std::string_view processor_id);

}  // namespace svp::audio
