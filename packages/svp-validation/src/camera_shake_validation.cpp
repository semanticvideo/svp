#include "camera_shake_validation.hpp"

#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"

#include "svp/media/canonical_timing.hpp"
#include "svp/vision/camera_shake/camera_shake_record_names.hpp"
#include "svp/vision/camera_shake/jitter_frequency.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>

namespace svp::validation {
namespace {

namespace camera_shake = svp::vision::camera_shake;

constexpr std::string_view kProcessorsEntry = "provenance/processors.jsonl";
// Measured values are written rounded to a millionth (§10.9), so two stated
// values that should be equal may differ by up to one rounding step.
constexpr double kRoundingStep = 0.000001;

std::string entry_path(std::string_view entry) { return "/" + std::string{entry}; }

std::string record_path(std::size_t line) {
  return entry_path(camera_shake::kCameraShakeEntry) + ":" + std::to_string(line);
}

std::optional<std::int64_t> integer_at(const nlohmann::json& object, std::string_view key) {
  if (!object.is_object()) return std::nullopt;
  const auto it = object.find(std::string{key});
  if (it == object.end() || !it->is_number_integer()) return std::nullopt;
  return it->get<std::int64_t>();
}

std::optional<double> number_at(const nlohmann::json& object, std::string_view key) {
  if (!object.is_object()) return std::nullopt;
  const auto it = object.find(std::string{key});
  if (it == object.end() || !it->is_number()) return std::nullopt;
  return it->get<double>();
}

std::optional<std::string> string_at(const nlohmann::json& object, std::string_view key) {
  if (!object.is_object()) return std::nullopt;
  const auto it = object.find(std::string{key});
  if (it == object.end() || !it->is_string()) return std::nullopt;
  return it->get<std::string>();
}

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
struct SummaryFacts {
  std::optional<std::string> target_id;
  std::optional<std::int64_t> start_us;
  std::optional<std::int64_t> end_us;
  bool no_range = false;
  std::optional<double> shake_limit_arcmin;
  std::optional<std::int64_t> within_limit;
  std::optional<std::int64_t> exceeds_limit;
  std::optional<std::int64_t> exceeds_limit_us;
  std::optional<double> window_rms_arcmin_max;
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

void read_scan(Checks& checks, const nlohmann::json& scan, const std::string& path,
               SummaryFacts& facts) {
  for (const std::string_view key : {"start_us", "end_us"}) {
    if (!nullable_integer(scan, key)) {
      checks.add(kCodeMediaInvalidCameraShakeSummary, path,
                 "scan." + std::string{key} + " is neither an integer nor null.");
    }
  }
  const auto decoded = integer_at(scan, "frames_decoded");
  const auto timed = integer_at(scan, "frames_timed");
  if (decoded && timed && *timed > *decoded) {
    checks.add(kCodeMediaInvalidCameraShakeSummary, path,
               "scan.frames_timed exceeds scan.frames_decoded.");
  }
  facts.start_us = integer_at(scan, "start_us");
  facts.end_us = integer_at(scan, "end_us");
  const bool has_range = facts.start_us.has_value() && facts.end_us.has_value();
  if (has_range && (*facts.start_us < 0 || *facts.end_us <= *facts.start_us)) {
    checks.add(kCodeMediaInvalidCameraShakeSummary, path,
               "scan.end_us is not after a non-negative scan.start_us.");
  }
  if (timed && (*timed > 0) != has_range) {
    checks.add(kCodeMediaInvalidCameraShakeSummary, path,
               "scan.start_us and scan.end_us must be integers exactly when frames are timed.");
  }
  if (!has_range) {
    facts.start_us.reset();
    facts.end_us.reset();
    facts.no_range = true;
  }
}

SummaryFacts check_summary(Checks& checks, const std::filesystem::path& package_path,
                           const svp::package::PackageLayout& layout, const nlohmann::json& schema,
                           const std::optional<std::unordered_set<std::string>>& processors) {
  SummaryFacts facts;
  const std::string summary_entry{camera_shake::kCameraShakeSummaryEntry};
  if (!layout.has_entry(summary_entry)) return facts;
  const std::string path = entry_path(summary_entry);
  const auto summary = read_json_from_package(package_path, summary_entry);
  if (!summary.has_value()) {
    checks.add(kCodeMediaInvalidCameraShakeSummary, path, summary.error_message);
    return facts;
  }
  for (const auto& issue : validate_json_schema_subset(summary.value, schema)) {
    checks.add(kCodeMediaInvalidCameraShakeSummary, path, issue.path + ": " + issue.message);
  }
  if (!summary.value.is_object()) return facts;

  facts.target_id = string_at(summary.value, "target_id");
  const auto processor = string_at(summary.value, "processor_id");
  if (processor && processors && !processors->contains(*processor)) {
    checks.add(kCodeMediaInvalidCameraShakeSummary, path,
               "processor_id does not resolve to a record in provenance/processors.jsonl.");
  }
  if (const auto policy = summary.value.find("policy"); policy != summary.value.end()) {
    facts.shake_limit_arcmin = number_at(*policy, "shake_limit_arcmin");
  }
  if (const auto counts = summary.value.find("span_counts"); counts != summary.value.end()) {
    facts.within_limit = integer_at(*counts, "within_limit");
    facts.exceeds_limit = integer_at(*counts, "exceeds_limit");
  }
  facts.exceeds_limit_us = integer_at(summary.value, "exceeds_limit_us");
  facts.window_rms_arcmin_max = number_at(summary.value, "window_rms_arcmin_max");

  const auto measured = integer_at(summary.value, "frames_measured");
  if (const auto scan = summary.value.find("scan");
      scan != summary.value.end() && scan->is_object()) {
    read_scan(checks, *scan, path, facts);
    const auto timed = integer_at(*scan, "frames_timed");
    if (measured && timed && *measured > *timed) {
      checks.add(kCodeMediaInvalidCameraShakeSummary, path,
                 "frames_measured exceeds scan.frames_timed.");
    }
  }
  return facts;
}

// The jitter's frequencies are both null or both numbers above 0, and null
// when the span has too few frames for a spectrum (§10.9 rule 6).
void check_frequencies(Checks& checks, const nlohmann::json& record,
                       const nlohmann::json& jitter, const std::string& path) {
  bool any_null = false;
  bool any_number = false;
  for (const std::string_view key : {"dominant_frequency_hz", "mean_frequency_hz"}) {
    const auto it = jitter.find(std::string{key});
    if (it == jitter.end()) continue;
    if (it->is_null()) {
      any_null = true;
    } else if (it->is_number() && it->get<double>() > 0.0) {
      any_number = true;
    } else {
      checks.add(kCodeMediaInvalidCameraShakeRecord, path,
                 "jitter." + std::string{key} + " is neither a number above 0 nor null.");
    }
  }
  if (any_null && any_number) {
    checks.add(kCodeMediaInvalidCameraShakeRecord, path,
               "jitter.dominant_frequency_hz and mean_frequency_hz are not both null or both "
               "numbers.");
  }
  const auto frames = integer_at(record, "frame_count");
  if (any_number && frames &&
      *frames < static_cast<std::int64_t>(camera_shake::kMinimumSpectrumFrames)) {
    checks.add(kCodeMediaInvalidCameraShakeRecord, path,
               "jitter frequencies are given for a span too short to have a spectrum.");
  }
}

// The span's own measurements agree with each other and with its mark.
void check_jitter(Checks& checks, const nlohmann::json& record, const SummaryFacts& facts,
                  const std::string& path) {
  const auto jitter = record.find("jitter");
  if (jitter == record.end() || !jitter->is_object()) return;
  check_frequencies(checks, record, *jitter, path);
  const auto rms = number_at(*jitter, "rms_arcmin");
  const auto peak = number_at(*jitter, "peak_arcmin");
  if (rms && peak && *rms > *peak + kRoundingStep) {
    checks.add(kCodeMediaInvalidCameraShakeRecord, path, "jitter.rms_arcmin exceeds peak_arcmin.");
  }
  const auto low = number_at(*jitter, "window_rms_arcmin_min");
  const auto high = number_at(*jitter, "window_rms_arcmin_max");
  if (low && high && *low > *high) {
    checks.add(kCodeMediaInvalidCameraShakeRecord, path,
               "jitter.window_rms_arcmin_min exceeds window_rms_arcmin_max.");
  }
  const auto exceeds = record.find("exceeds_limit");
  if (!facts.shake_limit_arcmin || !low || !high || exceeds == record.end() ||
      !exceeds->is_boolean()) {
    return;
  }
  const double limit = *facts.shake_limit_arcmin;
  const bool marked = exceeds->get<bool>();
  if ((marked && *low < limit - kRoundingStep) || (!marked && *high >= limit + kRoundingStep)) {
    checks.add(kCodeMediaInvalidCameraShakeRecord, path,
               "exceeds_limit disagrees with the span's windowed jitter and the policy's "
               "shake_limit_arcmin.");
  }
}

void check_timing(Checks& checks, const nlohmann::json& record, const SummaryFacts& facts,
                  const std::string& path, std::int64_t start, std::int64_t end) {
  if (end <= start) {
    checks.add(kCodeMediaInvalidCameraShakeTiming, path, "end_us is not after start_us.");
    return;
  }
  const auto start_sec = string_at(record, "start_sec");
  const auto end_sec = string_at(record, "end_sec");
  if (start >= 0 && ((start_sec && *start_sec != media::microseconds_to_seconds_string(start)) ||
                     (end_sec && *end_sec != media::microseconds_to_seconds_string(end)))) {
    checks.add(kCodeMediaInvalidCameraShakeTiming, path,
               "start_sec or end_sec does not state start_us or end_us.");
  }
  if (facts.no_range || (facts.start_us && facts.end_us &&
                         (start < *facts.start_us || end > *facts.end_us))) {
    checks.add(kCodeMediaInvalidCameraShakeTiming, path,
               "span lies outside the scanned range of the summary.");
  }
}

void check_totals(Checks& checks, const SummaryFacts& facts, std::int64_t within,
                  std::int64_t exceeding, std::int64_t exceeding_us, double window_max) {
  const std::string path = entry_path(camera_shake::kCameraShakeSummaryEntry);
  if ((facts.within_limit && *facts.within_limit != within) ||
      (facts.exceeds_limit && *facts.exceeds_limit != exceeding)) {
    checks.add(kCodeMediaInvalidCameraShakeSummary, path,
               "span_counts disagrees with the span records.");
  }
  if (facts.exceeds_limit_us && *facts.exceeds_limit_us != exceeding_us) {
    checks.add(kCodeMediaInvalidCameraShakeSummary, path,
               "exceeds_limit_us is not the total duration of the spans that exceed the limit.");
  }
  if (facts.window_rms_arcmin_max &&
      std::abs(*facts.window_rms_arcmin_max - window_max) > kRoundingStep) {
    checks.add(kCodeMediaInvalidCameraShakeSummary, path,
               "window_rms_arcmin_max is not the largest of the spans'.");
  }
}

}  // namespace

void add_camera_shake_findings(ValidationReport& report, const ValidationCodeRegistry& registry,
                               const std::filesystem::path& package_path,
                               const svp::package::PackageLayout& layout,
                               const nlohmann::json& span_schema,
                               const nlohmann::json& summary_schema) {
  Checks checks(report, registry);
  const auto processors = processor_ids(package_path, layout);
  const SummaryFacts facts =
      check_summary(checks, package_path, layout, summary_schema, processors);

  const std::string records_entry{camera_shake::kCameraShakeEntry};
  if (!layout.has_entry(records_entry)) return;
  const auto records = read_json_lines_from_package(package_path, records_entry);
  if (!records.has_value()) {
    checks.add(kCodeMediaInvalidCameraShakeRecord, entry_path(records_entry),
               records.error_message);
    return;
  }

  std::set<std::string> ids;
  std::int64_t within = 0;
  std::int64_t exceeding = 0;
  std::int64_t exceeding_us = 0;
  double window_max = 0.0;
  std::optional<std::int64_t> previous_end;
  for (const auto& record : records.records) {
    const std::string path = record_path(record.line);
    for (const auto& issue : validate_json_schema_subset(record.value, span_schema)) {
      checks.add(kCodeMediaInvalidCameraShakeRecord, path, issue.path + ": " + issue.message);
    }
    if (!record.value.is_object()) continue;
    if (const auto id = string_at(record.value, "id"); id && !ids.insert(*id).second) {
      checks.add(kCodeMediaInvalidCameraShakeRecord, path, "id repeats an earlier span.");
    }
    const auto target = string_at(record.value, "target_id");
    if (target && facts.target_id && *target != *facts.target_id) {
      checks.add(kCodeMediaInvalidCameraShakeRecord, path,
                 "target_id is not the summary's target_id.");
    }
    const auto processor = string_at(record.value, "processor_id");
    if (processor && processors && !processors->contains(*processor)) {
      checks.add(kCodeMediaInvalidCameraShakeRecord, path,
                 "processor_id does not resolve to a record in provenance/processors.jsonl.");
    }
    check_jitter(checks, record.value, facts, path);

    const auto start = integer_at(record.value, "start_us");
    const auto end = integer_at(record.value, "end_us");
    const auto exceeds = record.value.find("exceeds_limit");
    const bool marked = exceeds != record.value.end() && exceeds->is_boolean() &&
                        exceeds->get<bool>();
    if (marked) {
      ++exceeding;
    } else {
      ++within;
    }
    if (const auto jitter = record.value.find("jitter"); jitter != record.value.end()) {
      window_max = std::max(window_max, number_at(*jitter, "window_rms_arcmin_max").value_or(0.0));
    }
    if (!start || !end) continue;
    if (marked) exceeding_us += *end - *start;
    check_timing(checks, record.value, facts, path, *start, *end);
    if (previous_end && *start < *previous_end) {
      checks.add(kCodeMediaInvalidCameraShakeTiming, path,
                 "span is not after the span before it: spans are ordered and never overlap.");
    }
    previous_end = std::max(previous_end.value_or(*end), *end);
  }
  check_totals(checks, facts, within, exceeding, exceeding_us, window_max);
}

}  // namespace svp::validation
