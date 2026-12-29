#pragma once

#include "svp/package/package_layout.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_set>

namespace svp::validation::signal_health {

// The original_audio_stream_ids of audio_absence.json. Absent when the entry
// is missing, unreadable, or malformed, so membership cannot be checked; a
// present but empty list is authoritative.
[[nodiscard]] std::optional<std::unordered_set<std::string>> recorded_audio_stream_ids(
    const std::filesystem::path& package_path, const svp::package::PackageLayout& layout);

// The id of every record in provenance/processors.jsonl. Absent when the
// entry is missing or unreadable.
[[nodiscard]] std::optional<std::unordered_set<std::string>> processor_record_ids(
    const std::filesystem::path& package_path, const svp::package::PackageLayout& layout);

}  // namespace svp::validation::signal_health
