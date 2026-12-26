// RC2 §23.10: picture health spans agree with their schema, their kind, each
// other, the summary, and provenance.

#include "svp/package/package_writer.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/validator.hpp"

#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace {

using Json = nlohmann::json;

Json span(std::string id, std::string kind, std::int64_t start, std::int64_t end, Json measurements) {
  return {{"id", std::move(id)},
          {"start_us", start},
          {"end_us", end},
          {"start_sec", std::to_string(start / 1000000) + "." +
                            std::to_string(1000 + start % 1000000 / 1000).substr(1)},
          {"end_sec", std::to_string(end / 1000000) + "." +
                          std::to_string(1000 + end % 1000000 / 1000).substr(1)},
          {"target_type", "video_stream"},
          {"target_id", "vstream_0001"},
          {"kind", std::move(kind)},
          {"frame_count", 30},
          {"starts_at_head", start == 0},
          {"ends_at_tail", end == 10000000},
          {"luma_mean", 0.1},
          {"measurements", std::move(measurements)},
          {"processor_id", "proc_picture_health_0001"}};
}

struct Layer {
  Json spans = Json::array();
  Json summary;
};

// Black at the head, a frozen picture, and black at the tail of a 10 s scan.
Layer valid_layer() {
  Layer layer;
  layer.spans.push_back(span("pich_00000001", "black", 0, 1000000,
                             {{"black_area_min", 1.0}, {"luma_max", 0.0}}));
  layer.spans.push_back(span("pich_00000002", "freeze", 3000000, 6000000, {{"delta_max", 0.0}}));
  layer.spans.push_back(span("pich_00000003", "black", 9000000, 10000000,
                             {{"black_area_min", 0.99}, {"luma_max", 0.05}}));
  std::ifstream example(std::filesystem::path(SVP_SOURCE_DIR) / "fixtures" / "schemas" /
                        "picture-health-summary" / "valid" / "complete.json");
  layer.summary = Json::parse(example);
  layer.summary["scan"]["start_us"] = 0;
  layer.summary["scan"]["end_us"] = 10000000;
  layer.summary["span_counts"] = {
      {"black", 2}, {"freeze", 1}, {"flash", 0}, {"crushed", 0}, {"clipped", 0}};
  return layer;
}

// Picture health findings of each code for a skeleton package holding `layer`.
std::map<std::string_view, std::size_t> findings_for(const Layer& layer) {
  const auto root = std::filesystem::temp_directory_path() / "svp-picture-health-validation";
  std::filesystem::remove_all(root);
  const auto staging = root / "staging";
  std::filesystem::create_directories(staging / "media" / "video");
  std::filesystem::create_directories(staging / "provenance");
  {
    std::ofstream records(staging / "media" / "video" / "picture_health.jsonl");
    for (const Json& record : layer.spans) records << record.dump() << "\n";
  }
  std::ofstream(staging / "media" / "video" / "picture_health_summary.json")
      << layer.summary.dump();
  std::ofstream(staging / "provenance" / "processors.jsonl")
      << Json{{"id", "proc_picture_health_0001"}}.dump() << "\n";
  const Json manifest = {{"svp_version", "1.0-rc.2"},
                         {"package_id", "svp_test_picture_health"},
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

  std::map<std::string_view, std::size_t> counts;
  for (const std::string_view code :
       {svp::validation::kCodeMediaInvalidPictureHealthRecord,
        svp::validation::kCodeMediaInvalidPictureHealthTiming,
        svp::validation::kCodeMediaInvalidPictureHealthSummary}) {
    counts[code] = static_cast<std::size_t>(
        std::count_if(report.errors.begin(), report.errors.end(),
                      [code](const auto& finding) { return finding.code == code; }));
  }
  return counts;
}

std::size_t count(const Layer& layer, std::string_view code) { return findings_for(layer)[code]; }

std::size_t total(const Layer& layer) {
  std::size_t all = 0;
  for (const auto& [code, found] : findings_for(layer)) all += found;
  return all;
}

void test_a_consistent_layer_passes() { assert(total(valid_layer()) == 0); }

void test_measurements_belong_to_their_kind() {
  Layer layer = valid_layer();
  layer.spans[1]["measurements"] = {{"black_area_min", 1.0}, {"luma_max", 0.0}};
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthRecord) > 0);
  layer = valid_layer();
  layer.spans[0]["measurements"].erase("luma_max");
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthRecord) > 0);
  layer = valid_layer();
  layer.spans[2]["id"] = layer.spans[0]["id"];
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthRecord) > 0);
  layer = valid_layer();
  layer.spans[0]["processor_id"] = "proc_missing_0001";
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthRecord) > 0);
}

void test_spans_keep_their_order_range_and_flags() {
  Layer layer = valid_layer();
  std::swap(layer.spans[0], layer.spans[1]);
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthTiming) > 0);
  layer = valid_layer();
  layer.spans[2] = span("pich_00000003", "black", 500000, 2000000,
                        {{"black_area_min", 1.0}, {"luma_max", 0.0}});
  std::swap(layer.spans[1], layer.spans[2]);
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthTiming) > 0);
  layer = valid_layer();
  layer.spans[0]["starts_at_head"] = false;
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthTiming) > 0);
  layer = valid_layer();
  layer.summary["scan"]["end_us"] = 9500000;
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthTiming) > 0);
  // A scan that timed no frame has no range for any span to lie in.
  layer = valid_layer();
  layer.summary["scan"]["frames_timed"] = 0;
  layer.summary["scan"]["start_us"] = nullptr;
  layer.summary["scan"]["end_us"] = nullptr;
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthTiming) == 3);
}

void test_the_summary_agrees_with_the_spans() {
  Layer layer = valid_layer();
  layer.summary["span_counts"]["freeze"] = 0;
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthSummary) > 0);
  layer = valid_layer();
  layer.summary["scan"]["frames_timed"] = 0;
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthSummary) > 0);
  layer = valid_layer();
  layer.summary["target_id"] = "vstream_0002";
  assert(count(layer, svp::validation::kCodeMediaInvalidPictureHealthRecord) > 0);
}

}  // namespace

int main() {
  test_a_consistent_layer_passes();
  test_measurements_belong_to_their_kind();
  test_spans_keep_their_order_range_and_flags();
  test_the_summary_agrees_with_the_spans();
  return 0;
}
