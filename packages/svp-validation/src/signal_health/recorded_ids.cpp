#include "signal_health/recorded_ids.hpp"

#include "record_file_reader.hpp"

#include <string_view>

namespace svp::validation::signal_health {
namespace {

constexpr std::string_view kAudioAbsenceEntry = "media/audio/audio_absence.json";
constexpr std::string_view kProcessorsEntry = "provenance/processors.jsonl";

}  // namespace

std::optional<std::unordered_set<std::string>> recorded_audio_stream_ids(
    const std::filesystem::path& package_path, const svp::package::PackageLayout& layout) {
  if (!layout.has_entry(std::string{kAudioAbsenceEntry})) {
    return std::nullopt;
  }
  const auto absence = read_json_from_package(package_path, std::string{kAudioAbsenceEntry});
  if (!absence.has_value() || !absence.value.is_object()) {
    return std::nullopt;
  }
  const auto it = absence.value.find("original_audio_stream_ids");
  if (it == absence.value.end() || !it->is_array()) {
    return std::nullopt;
  }
  std::unordered_set<std::string> ids;
  for (const nlohmann::json& id : *it) {
    if (!id.is_string()) {
      return std::nullopt;
    }
    ids.insert(id.get<std::string>());
  }
  return ids;
}

std::optional<std::unordered_set<std::string>> processor_record_ids(
    const std::filesystem::path& package_path, const svp::package::PackageLayout& layout) {
  if (!layout.has_entry(std::string{kProcessorsEntry})) {
    return std::nullopt;
  }
  const auto records = read_json_lines_from_package(package_path, std::string{kProcessorsEntry});
  if (!records.has_value()) {
    return std::nullopt;
  }
  std::unordered_set<std::string> ids;
  for (const auto& record : records.records) {
    const auto it = record.value.find("id");
    if (record.value.is_object() && it != record.value.end() && it->is_string()) {
      ids.insert(it->get<std::string>());
    }
  }
  return ids;
}

}  // namespace svp::validation::signal_health
