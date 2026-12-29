#pragma once

#include "signal_health/signal_health_context.hpp"

#include <nlohmann/json_fwd.hpp>

namespace svp::validation::signal_health {

// Checks every signal_health.jsonl record: schema, processor record, window
// timing and order per target, target resolution, and value shapes against
// the channel count the summary states. Returns what each target's records
// add up to.
[[nodiscard]] RecordTotalsByTarget check_records(const SignalHealthContext& context,
                                                 const nlohmann::json& record_schema,
                                                 const SummaryStreams& summary);

}  // namespace svp::validation::signal_health
