#pragma once

#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace svp::validation::signal_health {

inline constexpr std::string_view kRecordsEntry = "media/audio/signal_health.jsonl";
inline constexpr std::string_view kSummaryEntry = "media/audio/signal_health_summary.json";

// What the record and summary checks share.
struct SignalHealthContext {
  ValidationReport& report;
  const ValidationCodeRegistry& registry;
  const std::filesystem::path& package_path;
  const svp::package::PackageLayout& layout;
  // Recorded original stream IDs; absent when audio_absence.json cannot say.
  std::optional<std::unordered_set<std::string>> stream_ids;
  // Processor record IDs; absent when provenance/processors.jsonl cannot say.
  std::optional<std::unordered_set<std::string>> processor_ids;

  void add(std::string_view code, const std::string& path, const std::string& message) const;
};

// What the summary states about one stream, for checking its records.
struct SummaryStream {
  std::optional<std::int64_t> channels;
  std::optional<double> sample_peak_dbfs;
  bool sample_peak_is_null = false;
  std::optional<std::int64_t> clipped_sample_count;
  std::optional<std::int64_t> clip_run_count;
  std::optional<std::int64_t> click_count;
};

// Absent when the summary is missing or unreadable.
using SummaryStreams = std::optional<std::unordered_map<std::string, SummaryStream>>;

// What the records of one stream add up to.
struct RecordTotals {
  std::optional<double> max_sample_peak_dbfs;
  std::int64_t clipped_sample_count = 0;
  std::int64_t clip_run_count = 0;
  std::int64_t click_count = 0;
};

using RecordTotalsByTarget = std::unordered_map<std::string, RecordTotals>;

[[nodiscard]] std::string entry_path(std::string_view entry);
[[nodiscard]] std::string record_path(std::size_t line);

}  // namespace svp::validation::signal_health
