#include "signal_health/value_shapes.hpp"

#include <cmath>

namespace svp::validation::signal_health {
namespace {

bool finite_number(const nlohmann::json& value) {
  return value.is_number() && std::isfinite(value.get<double>());
}

bool unit_range(const nlohmann::json& value) {
  return finite_number(value) && value.get<double>() >= -1.0 && value.get<double>() <= 1.0;
}

}  // namespace

std::string level_issue(const nlohmann::json& value) {
  if (value.is_null()) {
    return {};
  }
  if (!finite_number(value)) {
    return "is neither a finite number nor null";
  }
  if (value.get<double>() > 0.0) {
    return "is above full scale";
  }
  return {};
}

std::string dc_offset_issue(const nlohmann::json& value,
                            std::optional<std::int64_t> channels, bool allow_null) {
  if (!value.is_array()) {
    return "dc_offset is not an array";
  }
  if (channels.has_value() && static_cast<std::int64_t>(value.size()) != *channels) {
    return "dc_offset has " + std::to_string(value.size()) + " entries for " +
           std::to_string(*channels) + " channels";
  }
  for (const nlohmann::json& entry : value) {
    if (entry.is_null() && allow_null) {
      continue;
    }
    if (!unit_range(entry)) {
      return "dc_offset has an entry that is not a finite number in [-1, 1]";
    }
  }
  return {};
}

std::string correlation_issue(const nlohmann::json& value,
                              std::optional<std::int64_t> channels) {
  if (value.is_null()) {
    if (channels.has_value() && *channels > 1) {
      return "inter_channel_correlation is null for a stream with " +
             std::to_string(*channels) + " channels";
    }
    return {};
  }
  if (!value.is_array()) {
    return "inter_channel_correlation is neither an array nor null";
  }
  if (channels.has_value()) {
    if (*channels < 2) {
      return "inter_channel_correlation is not null for a mono stream";
    }
    const std::int64_t pairs = *channels * (*channels - 1) / 2;
    if (static_cast<std::int64_t>(value.size()) != pairs) {
      return "inter_channel_correlation has " + std::to_string(value.size()) +
             " entries for " + std::to_string(pairs) + " channel pairs";
    }
  }
  for (const nlohmann::json& entry : value) {
    if (!entry.is_null() && !unit_range(entry)) {
      return "inter_channel_correlation has an entry that is neither null nor a "
             "finite number in [-1, 1]";
    }
  }
  return {};
}

}  // namespace svp::validation::signal_health
