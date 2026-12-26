// RC2 §23.9: signal_health.jsonl and signal_health_summary.json have the shape
// of their schemas, cover the recorded streams, name a processor record, and
// agree with each other.

#include "svp/package/package_writer.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/validator.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>

namespace {

using Json = nlohmann::json;

struct Layer {
  Json records = Json::array();
  Json summary;
};

Json record(std::int64_t index, std::int64_t start_us, std::int64_t end_us) {
  return {{"id", "health_0000000" + std::to_string(index)},
          {"start_us", start_us},
          {"end_us", end_us},
          {"start_sec", "0.000"},
          {"end_sec", "0.400"},
          {"target_type", "audio_stream"},
          {"target_id", "astream_0001"},
          {"sample_peak_dbfs", -3.5},
          {"clipped_sample_count", 4},
          {"clip_run_count", 1},
          {"click_count", 1},
          {"dc_offset", {0.0001, -0.0002}},
          {"inter_channel_correlation", {0.91}},
          {"processor_id", "proc_signal_health_0001"}};
}

Layer valid_layer() {
  Layer layer;
  layer.records.push_back(record(0, 0, 400000));
  layer.records.push_back(record(1, 400000, 650000));
  layer.summary = {
      {"schema_version", "svp-signal-health-summary-v1"},
      {"window_us", 400000},
      {"detector_policy",
       {{"policy_version", "svp-signal-health-policy-v1"},
        {"clip_level_dbfs", -0.01},
        {"clip_min_run_samples", 3},
        {"click_guard_samples", 3},
        {"click_background_span_us", 1000},
        {"click_threshold_db", 20.0},
        {"click_min_level_dbfs", -60.0},
        {"edge_duration_us", 10000}}},
      {"streams",
       {{{"target_id", "astream_0001"},
         {"sample_peak_dbfs", -3.5},
         {"clipped_sample_count", 8},
         {"clip_run_count", 2},
         {"click_count", 2},
         {"dc_offset", {0.0001, -0.0002}},
         {"inter_channel_correlation", {0.91}},
         {"start_edge_peak_dbfs", -40.0},
         {"end_edge_peak_dbfs", nullptr},
         {"channels", 2},
         {"sample_rate", 48000}}}},
      {"processor_id", "proc_signal_health_0001"}};
  return layer;
}

// Signal health findings for a skeleton package holding `layer`.
std::size_t findings_for(const Layer& layer, std::string_view code) {
  const auto root = std::filesystem::temp_directory_path() / "svp-signal-health-validation";
  std::filesystem::remove_all(root);
  const auto staging = root / "staging";
  std::filesystem::create_directories(staging / "media" / "audio");
  std::filesystem::create_directories(staging / "provenance");
  std::ofstream(staging / "media" / "audio" / "audio_absence.json")
      << Json{{"original_audio_stream_ids", {"astream_0001"}}}.dump();
  {
    std::ofstream records(staging / "media" / "audio" / "signal_health.jsonl");
    for (const Json& line : layer.records) {
      records << line.dump() << "\n";
    }
  }
  std::ofstream(staging / "media" / "audio" / "signal_health_summary.json")
      << layer.summary.dump();
  std::ofstream(staging / "provenance" / "processors.jsonl")
      << Json{{"id", "proc_signal_health_0001"}}.dump() << "\n";
  const Json manifest = {{"svp_version", "1.0-rc.2"},
                         {"package_id", "svp_test_signal_health"},
                         {"created_utc", "2026-12-26T00:00:00Z"},
                         {"primary_media_id", "media_000001"},
                         {"timebase",
                          {{"unit", "microseconds"},
                           {"origin", "primary_presentation_start"},
                           {"source_timebase_mode", "exact_rational"},
                           {"rounding", "round_half_to_even"}}}};
  const auto package = root / "test.svp";
  assert(svp::package::write_package_skeleton(package, staging, "", manifest));

  const auto spec = std::filesystem::path(SVP_SOURCE_DIR) / "spec";
  svp::validation::ValidatorOptions options;
  options.validation_codes_path = spec / "registries" / "validation-codes.json";
  options.registry_root_path = spec / "registries";
  options.schema_root_path = spec / "schemas";
  const auto report = svp::validation::validate_package(package, options);
  std::filesystem::remove_all(root);
  return static_cast<std::size_t>(
      std::count_if(report.errors.begin(), report.errors.end(),
                    [code](const auto& finding) { return finding.code == code; }));
}

std::size_t all_signal_health_findings(const Layer& layer) {
  std::size_t total = 0;
  for (const std::string_view code :
       {svp::validation::kCodeMediaInvalidSignalHealthRecord,
        svp::validation::kCodeMediaInvalidSignalHealthTiming,
        svp::validation::kCodeMediaInvalidSignalHealthValue,
        svp::validation::kCodeMediaInvalidSignalHealthTarget,
        svp::validation::kCodeMediaInvalidSignalHealthSummary}) {
    total += findings_for(layer, code);
  }
  return total;
}

}  // namespace

int main() {
  using namespace svp::validation;
  assert(all_signal_health_findings(valid_layer()) == 0);

  Layer channels = valid_layer();
  channels.records[0]["dc_offset"] = {0.0001};
  assert(findings_for(channels, kCodeMediaInvalidSignalHealthValue) == 1);

  Layer mono_correlation = valid_layer();
  mono_correlation.summary["streams"][0]["channels"] = 1;
  mono_correlation.summary["streams"][0]["dc_offset"] = {0.0001};
  mono_correlation.summary["streams"][0]["inter_channel_correlation"] = nullptr;
  for (Json& line : mono_correlation.records) {
    line["dc_offset"] = {0.0001};
  }
  // Each record still carries a channel pair the mono stream cannot have.
  assert(findings_for(mono_correlation, kCodeMediaInvalidSignalHealthValue) == 2);

  Layer undercounted = valid_layer();
  undercounted.summary["streams"][0]["click_count"] = 1;
  assert(findings_for(undercounted, kCodeMediaInvalidSignalHealthSummary) == 1);

  Layer louder_window = valid_layer();
  louder_window.records[1]["sample_peak_dbfs"] = -1.0;
  assert(findings_for(louder_window, kCodeMediaInvalidSignalHealthSummary) == 1);

  // Three runs of at least three samples cannot hold eight samples.
  Layer short_runs = valid_layer();
  short_runs.summary["streams"][0]["clip_run_count"] = 3;
  assert(findings_for(short_runs, kCodeMediaInvalidSignalHealthSummary) == 1);

  Layer policy = valid_layer();
  policy.summary["detector_policy"]["clip_level_dbfs"] = -0.1;
  assert(findings_for(policy, kCodeMediaInvalidSignalHealthSummary) == 1);

  Layer target = valid_layer();
  target.records[1]["target_id"] = "astream_0009";
  // Not a recorded stream, and no stream of the summary.
  assert(findings_for(target, kCodeMediaInvalidSignalHealthTarget) == 2);

  Layer overlap = valid_layer();
  overlap.records[1]["start_us"] = 300000;
  assert(findings_for(overlap, kCodeMediaInvalidSignalHealthTiming) == 1);

  Layer processor = valid_layer();
  processor.records[0]["processor_id"] = "proc_unknown";
  assert(findings_for(processor, kCodeMediaInvalidSignalHealthRecord) == 1);

  Layer missing_stream = valid_layer();
  missing_stream.summary["streams"] = Json::array();
  assert(findings_for(missing_stream, kCodeMediaInvalidSignalHealthSummary) == 1);

  std::cout << "signal health validation tests passed\n";
  return 0;
}
