#pragma once

#include "signal_health/signal_health_context.hpp"

#include <nlohmann/json_fwd.hpp>

namespace svp::validation::signal_health {

// Checks signal_health_summary.json on its own: schema, processor record,
// value shapes, one stream per recorded original stream, and clipped samples
// that cover the stated runs. Returns the streams it states.
[[nodiscard]] SummaryStreams check_summary(const SignalHealthContext& context,
                                           const nlohmann::json& summary_schema);

// The summary covers every sample of a stream, so its peak and counts are at
// least what the stream's window records show.
void check_summary_covers_records(const SignalHealthContext& context,
                                  const SummaryStreams& summary,
                                  const RecordTotalsByTarget& totals);

}  // namespace svp::validation::signal_health
