#include "picture_health_validation.hpp"

#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"

#include "svp/media/canonical_timing.hpp"
#include "svp/vision/picture_health/picture_health_record_names.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <unordered_set>

namespace svp::validation {
namespace {

namespace picture_health = svp::vision::picture_health;

constexpr std::string_view kProcessorsEntry = "provenance/processors.jsonl";

std::string entry_path(std::string_view entry) { return "/" + std::string{entry}; }

std::string record_path(std::size_t line) {
  return entry_path(picture_health::kPictureHealthEntry) + ":" + std::to_string(line);
}

std::optional<std::int64_t> integer_at(const nlohmann::json& object, std::string_view key) {
  if (!object.is_object()) return std::nullopt;
  const auto it = object.find(std::string{key});
  if (it == object.end() || !it->is_number_integer()) return std::nullopt;
  return it->get<std::int64_t>();
}

std::optional<std::string> string_at(const nlohmann::json& object, std::string_view key) {
  if (!object.is_object()) return std::nullopt;
  const auto it = object.find(std::string{key});
  if (it == object.end() || !it->is_string()) return std::nullopt;
  return it->get<std::string>();
}

std::optional<std::size_t> kind_index(const std::string& name) {
  const auto& names = picture_health::kSpanKindNames;
  const auto it = std::find(names.begin(), names.end(), name);
  if (it == names.end()) return std::nullopt;
  return static_cast<std::size_t>(it - names.begin());
}

// The processor IDs of provenance/processors.jsonl; empty when the file is
// absent or unreadable, which its own checks report.
std::optional<std::unordered_set<std::string>> processor_ids(
    const std::filesystem::path& package_path, const svp::package::PackageLayout& layout) {
  if (!layout.has_entry(std::string{kProcessorsEntry})) return std::nullopt;
  const auto records = read_json_lines_from_package(package_path, std::string{kProcessorsEntry});
  if (!records.has_value()) return std::nullopt;
  std::unordered_set<std::string> ids;
  for (const auto& record : records.records) {
    if (const auto id = string_at(record.value, "id")) ids.insert(*id);
  }
  return ids;
}

// What the summary states that the span records must agree with.
struct ScanFacts {
  std::optional<std::string> target_id;
  std::optional<std::int64_t> start_us;
  std::optional<std::int64_t> end_us;
  // The summary's scan states no range: no frame was timed, so no span can
  // lie within it.
  bool no_range = false;
  std::optional<nlohmann::json> span_counts;
};

class Checks {
 public:
  Checks(ValidationReport& report, const ValidationCodeRegistry& registry)
      : report_(report), registry_(registry) {}

  void add(std::string_view code, const std::string& path, const std::string& message) {
    add_finding(report_, make_finding(registry_, code, path, message));
  }

 private:
  ValidationReport& report_;
  const ValidationCodeRegistry& registry_;
};

bool nullable_integer(const nlohmann::json& scan, std::string_view key) {
  const auto it = scan.find(std::string{key});
  return it != scan.end() && (it->is_null() || it->is_number_integer());
}

ScanFacts check_summary(Checks& checks, const std::filesystem::path& package_path,
                        const svp::package::PackageLayout& layout, const nlohmann::json& schema,
                        const std::optional<std::unordered_set<std::string>>& processors) {
  ScanFacts facts;
  const std::string summary_entry{picture_health::kPictureHealthSummaryEntry};
  if (!layout.has_entry(summary_entry)) return facts;
  const std::string path = entry_path(summary_entry);
  const auto summary = read_json_from_package(package_path, summary_entry);
  if (!summary.has_value()) {
    checks.add(kCodeMediaInvalidPictureHealthSummary, path, summary.error_message);
    return facts;
  }
  for (const auto& issue : validate_json_schema_subset(summary.value, schema)) {
    checks.add(kCodeMediaInvalidPictureHealthSummary, path, issue.path + ": " + issue.message);
  }
  if (!summary.value.is_object()) return facts;

  facts.target_id = string_at(summary.value, "target_id");
  if (const auto counts = summary.value.find("span_counts");
      counts != summary.value.end() && counts->is_object()) {
    facts.span_counts = *counts;
  }
  const auto processor = string_at(summary.value, "processor_id");
  if (processor && processors && !processors->contains(*processor)) {
    checks.add(kCodeMediaInvalidPictureHealthSummary, path,
               "processor_id does not resolve to a record in provenance/processors.jsonl.");
  }

  const auto scan_it = summary.value.find("scan");
  if (scan_it == summary.value.end() || !scan_it->is_object()) return facts;
  const nlohmann::json& scan = *scan_it;
  for (const std::string_view key : {"frames_stated", "start_us", "end_us"}) {
    if (!nullable_integer(scan, key)) {
      checks.add(kCodeMediaInvalidPictureHealthSummary, path,
                 "scan." + std::string{key} + " is neither an integer nor null.");
    }
  }
  const auto decoded = integer_at(scan, "frames_decoded");
  const auto timed = integer_at(scan, "frames_timed");
  if (decoded && timed && *timed > *decoded) {
    checks.add(kCodeMediaInvalidPictureHealthSummary, path,
               "scan.frames_timed exceeds scan.frames_decoded.");
  }
  facts.start_us = integer_at(scan, "start_us");
  facts.end_us = integer_at(scan, "end_us");
  const bool has_range = facts.start_us.has_value() && facts.end_us.has_value();
  if (has_range && (*facts.start_us < 0 || *facts.end_us <= *facts.start_us)) {
    checks.add(kCodeMediaInvalidPictureHealthSummary, path,
               "scan.end_us is not after a non-negative scan.start_us.");
  }
  if (timed && (*timed > 0) != has_range) {
    checks.add(kCodeMediaInvalidPictureHealthSummary, path,
               "scan.start_us and scan.end_us must be integers exactly when frames are timed.");
  }
  if (!has_range) {
    facts.start_us.reset();
    facts.end_us.reset();
    facts.no_range = true;
  }
  return facts;
}

void check_measurements(Checks& checks, const nlohmann::json& record, std::size_t kind,
                        const std::string& path) {
  const auto it = record.find("measurements");
  if (it == record.end() || !it->is_object()) return;
  const auto names = picture_health::measurement_names(static_cast<picture_health::SpanKind>(kind));
  for (const std::string_view name : names) {
    if (!it->contains(std::string{name})) {
      checks.add(kCodeMediaInvalidPictureHealthRecord, path,
                 "measurements." + std::string{name} + " is missing for its kind.");
    }
  }
  for (const auto& [name, value] : it->items()) {
    if (std::find(names.begin(), names.end(), name) == names.end()) {
      checks.add(kCodeMediaInvalidPictureHealthRecord, path,
                 "measurements." + name + " does not belong to its kind.");
    }
  }
  const auto total = integer_at(*it, "transition_count");
  const auto window = integer_at(*it, "transitions_per_window_max");
  if (total && window && *window > *total) {
    checks.add(kCodeMediaInvalidPictureHealthRecord, path,
               "transitions_per_window_max exceeds transition_count.");
  }
}

void check_timing(Checks& checks, const nlohmann::json& record, const ScanFacts& facts,
                  const std::string& path, std::int64_t start, std::int64_t end) {
  if (end <= start) {
    checks.add(kCodeMediaInvalidPictureHealthTiming, path, "end_us is not after start_us.");
    return;
  }
  const auto start_sec = string_at(record, "start_sec");
  const auto end_sec = string_at(record, "end_sec");
  if (start >= 0 && ((start_sec && *start_sec != media::microseconds_to_seconds_string(start)) ||
                     (end_sec && *end_sec != media::microseconds_to_seconds_string(end)))) {
    checks.add(kCodeMediaInvalidPictureHealthTiming, path,
               "start_sec or end_sec does not state start_us or end_us.");
  }
  if (facts.no_range) {
    checks.add(kCodeMediaInvalidPictureHealthTiming, path,
               "span lies outside the scanned range of the summary.");
    return;
  }
  if (!facts.start_us || !facts.end_us) return;
  if (start < *facts.start_us || end > *facts.end_us) {
    checks.add(kCodeMediaInvalidPictureHealthTiming, path,
               "span lies outside the scanned range of the summary.");
  }
  const auto flag = [&](std::string_view key) {
    const auto it = record.find(std::string{key});
    return it != record.end() && it->is_boolean() ? std::optional<bool>(it->get<bool>())
                                                  : std::nullopt;
  };
  const auto head = flag("starts_at_head");
  const auto tail = flag("ends_at_tail");
  if ((head && *head != (start == *facts.start_us)) || (tail && *tail != (end == *facts.end_us))) {
    checks.add(kCodeMediaInvalidPictureHealthTiming, path,
               "starts_at_head or ends_at_tail disagrees with the scanned range.");
  }
}

}  // namespace

void add_picture_health_findings(ValidationReport& report,
                                 const ValidationCodeRegistry& registry,
                                 const std::filesystem::path& package_path,
                                 const svp::package::PackageLayout& layout,
                                 const nlohmann::json& span_schema,
                                 const nlohmann::json& summary_schema) {
  Checks checks(report, registry);
  const auto processors = processor_ids(package_path, layout);
  const ScanFacts facts = check_summary(checks, package_path, layout, summary_schema, processors);

  const std::string records_entry{picture_health::kPictureHealthEntry};
  if (!layout.has_entry(records_entry)) return;
  const auto records = read_json_lines_from_package(package_path, records_entry);
  if (!records.has_value()) {
    checks.add(kCodeMediaInvalidPictureHealthRecord, entry_path(records_entry),
               records.error_message);
    return;
  }

  std::set<std::string> ids;
  std::array<std::size_t, picture_health::kSpanKindNames.size()> counts{};
  std::array<std::optional<std::int64_t>, picture_health::kSpanKindNames.size()> kind_end{};
  std::optional<std::tuple<std::int64_t, std::size_t, std::int64_t>> previous;
  for (const auto& record : records.records) {
    const std::string path = record_path(record.line);
    for (const auto& issue : validate_json_schema_subset(record.value, span_schema)) {
      checks.add(kCodeMediaInvalidPictureHealthRecord, path, issue.path + ": " + issue.message);
    }
    if (!record.value.is_object()) continue;
    if (const auto id = string_at(record.value, "id"); id && !ids.insert(*id).second) {
      checks.add(kCodeMediaInvalidPictureHealthRecord, path, "id repeats an earlier span.");
    }
    const auto target = string_at(record.value, "target_id");
    if (target && facts.target_id && *target != *facts.target_id) {
      checks.add(kCodeMediaInvalidPictureHealthRecord, path,
                 "target_id is not the summary's target_id.");
    }
    const auto processor = string_at(record.value, "processor_id");
    if (processor && processors && !processors->contains(*processor)) {
      checks.add(kCodeMediaInvalidPictureHealthRecord, path,
                 "processor_id does not resolve to a record in provenance/processors.jsonl.");
    }

    const auto kind_name = string_at(record.value, "kind");
    const std::optional<std::size_t> kind = kind_name ? kind_index(*kind_name) : std::nullopt;
    if (!kind) continue;
    ++counts[*kind];
    check_measurements(checks, record.value, *kind, path);

    const auto start = integer_at(record.value, "start_us");
    const auto end = integer_at(record.value, "end_us");
    if (!start || !end) continue;
    check_timing(checks, record.value, facts, path, *start, *end);
    const auto order = std::make_tuple(*start, *kind, *end);
    if (previous && order < *previous) {
      checks.add(kCodeMediaInvalidPictureHealthTiming, path,
                 "span is not ordered by start_us, kind, and end_us.");
    }
    previous = order;
    if (kind_end[*kind] && *start < *kind_end[*kind]) {
      checks.add(kCodeMediaInvalidPictureHealthTiming, path,
                 "span overlaps an earlier span of its kind.");
    }
    kind_end[*kind] = std::max(kind_end[*kind].value_or(*end), *end);
  }

  if (!facts.span_counts) return;
  for (std::size_t kind = 0; kind < counts.size(); ++kind) {
    const auto stated = integer_at(*facts.span_counts, picture_health::kSpanKindNames[kind]);
    if (stated && *stated != static_cast<std::int64_t>(counts[kind])) {
      checks.add(kCodeMediaInvalidPictureHealthSummary,
                 entry_path(picture_health::kPictureHealthSummaryEntry),
                 "span_counts." + std::string{picture_health::kSpanKindNames[kind]} +
                     " disagrees with the span records.");
    }
  }
}

}  // namespace svp::validation
