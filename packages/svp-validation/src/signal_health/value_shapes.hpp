#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>

namespace svp::validation::signal_health {

// Each returns an empty string when the value has the Section 10.7 shape and
// otherwise says what is wrong. `channels` is absent when it is not known.

// A finite level at or below full scale, or null.
[[nodiscard]] std::string level_issue(const nlohmann::json& value);

// One entry per channel; each a finite fraction of full scale in [-1, 1], or
// null where `allow_null` (a summary stream without samples).
[[nodiscard]] std::string dc_offset_issue(const nlohmann::json& value,
                                          std::optional<std::int64_t> channels,
                                          bool allow_null);

// null for a mono stream; otherwise one entry per channel pair, each a finite
// coefficient in [-1, 1] or null.
[[nodiscard]] std::string correlation_issue(const nlohmann::json& value,
                                            std::optional<std::int64_t> channels);

}  // namespace svp::validation::signal_health
