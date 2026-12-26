// RC2 §23.11: camera shake spans whose jitter frequencies are neither both
// numbers above 0 nor both null, or are given for a span too short to have a
// spectrum, are reported.

#include "svp/package/package_writer.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/validator.hpp"

#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace {

using Json = nlohmann::json;

const std::filesystem::path kFixtures = std::filesystem::path(SVP_SOURCE_DIR) / "fixtures" /
                                        "schemas";

Json fixture(const std::string& schema, const std::string& name) {
  std::ifstream file(kFixtures / schema / "valid" / name);
  return Json::parse(file);
}

struct Layer {
  Json spans = Json::array();
  Json summary;
};

// A shaky span, a short span without a spectrum, and a steady span with one,
// over the summary's 13 s scan.
Layer valid_layer() {
  Layer layer;
  layer.spans.push_back(fixture("camera-shake-span", "exceeds_limit.json"));
  layer.spans.push_back(fixture("camera-shake-span", "short_without_spectrum.json"));
  Json steady = layer.spans.back();
  steady["id"] = "cshk_00000003";
  steady["start_us"] = 11560000;
  steady["end_us"] = 13000000;
  steady["start_sec"] = "11.560";
  steady["end_sec"] = "13.000";
  steady["frame_count"] = 36;
  steady["jitter"]["dominant_frequency_hz"] = 6.25;
  steady["jitter"]["mean_frequency_hz"] = 7.1;
  layer.spans.push_back(steady);
  layer.summary = fixture("camera-shake-summary", "complete.json");
  return layer;
}

// Camera shake record findings for a skeleton package holding `layer`.
std::size_t record_findings(const Layer& layer) {
  const auto root = std::filesystem::temp_directory_path() / "svp-camera-shake-validation";
  std::filesystem::remove_all(root);
  const auto staging = root / "staging";
  std::filesystem::create_directories(staging / "media" / "video");
  std::filesystem::create_directories(staging / "provenance");
  {
    std::ofstream records(staging / "media" / "video" / "camera_shake.jsonl");
    for (const Json& record : layer.spans) records << record.dump() << "\n";
  }
  std::ofstream(staging / "media" / "video" / "camera_shake_summary.json")
      << layer.summary.dump();
  std::ofstream(staging / "provenance" / "processors.jsonl")
      << Json{{"id", "proc_camera_shake_0001"}}.dump() << "\n";
  const Json manifest = {{"svp_version", "1.0-rc.2"},
                         {"package_id", "svp_test_camera_shake"},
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
      std::count_if(report.errors.begin(), report.errors.end(), [](const auto& finding) {
        return finding.code == svp::validation::kCodeMediaInvalidCameraShakeRecord;
      }));
}

void test_a_consistent_layer_passes() { assert(record_findings(valid_layer()) == 0); }

void test_frequencies_are_numbers_above_zero_or_null() {
  for (const Json& wrong : {Json("abc"), Json(-5), Json::object(), Json(0)}) {
    Layer layer = valid_layer();
    layer.spans[2]["jitter"]["dominant_frequency_hz"] = wrong;
    assert(record_findings(layer) > 0);
    layer = valid_layer();
    layer.spans[2]["jitter"]["mean_frequency_hz"] = wrong;
    assert(record_findings(layer) > 0);
  }
}

void test_frequencies_are_null_together() {
  Layer layer = valid_layer();
  layer.spans[2]["jitter"]["mean_frequency_hz"] = nullptr;
  assert(record_findings(layer) > 0);
  layer = valid_layer();
  layer.spans[1]["jitter"]["dominant_frequency_hz"] = 4.0;
  assert(record_findings(layer) > 0);
}

void test_a_span_too_short_for_a_spectrum_has_no_frequencies() {
  Layer layer = valid_layer();
  layer.spans[1]["jitter"]["dominant_frequency_hz"] = 4.0;
  layer.spans[1]["jitter"]["mean_frequency_hz"] = 4.5;
  assert(record_findings(layer) > 0);
}

}  // namespace

int main() {
  test_a_consistent_layer_passes();
  test_frequencies_are_numbers_above_zero_or_null();
  test_frequencies_are_null_together();
  test_a_span_too_short_for_a_spectrum_has_no_frequencies();
  return 0;
}
