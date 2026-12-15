#pragma once

// Typed, non-throwing access to fields of one parsed package record, and the
// report path of a record. A field of the wrong type reads as absent; schema
// checks report the type error.

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace svp::validation {

[[nodiscard]] inline std::optional<std::string> json_string_field(const nlohmann::json& record,
                                                                  std::string_view key) {
  if (!record.is_object()) {
    return std::nullopt;
  }
  const auto found = record.find(std::string{key});
  if (found == record.end() || !found->is_string()) {
    return std::nullopt;
  }
  return found->get<std::string>();
}

[[nodiscard]] inline std::optional<std::int64_t> json_integer_field(const nlohmann::json& record,
                                                                    std::string_view key) {
  if (!record.is_object()) {
    return std::nullopt;
  }
  const auto found = record.find(std::string{key});
  if (found == record.end() || !found->is_number_integer()) {
    return std::nullopt;
  }
  return found->get<std::int64_t>();
}

// The strings of a JSON array, without order; nullopt when `value` is
// anything else.
[[nodiscard]] inline std::optional<std::set<std::string>> json_string_set(
    const nlohmann::json& value) {
  if (!value.is_array()) {
    return std::nullopt;
  }
  std::set<std::string> strings;
  for (const auto& item : value) {
    if (!item.is_string()) {
      return std::nullopt;
    }
    strings.insert(item.get<std::string>());
  }
  return strings;
}

[[nodiscard]] inline bool json_has_field(const nlohmann::json& record, std::string_view key) {
  return record.is_object() && record.contains(std::string{key});
}

// "/<entry>" for a whole entry, "/<entry>:<line>" for one JSONL record.
[[nodiscard]] inline std::string entry_report_path(std::string_view entry) {
  return "/" + std::string{entry};
}

[[nodiscard]] inline std::string record_report_path(std::string_view entry, std::size_t line) {
  return entry_report_path(entry) + ":" + std::to_string(line);
}

}  // namespace svp::validation
