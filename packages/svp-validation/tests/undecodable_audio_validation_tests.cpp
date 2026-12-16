// RC2 §23.8: undecodable_audio_streams in audio_absence.json has the shape of
// undecodable-audio-stream.schema.json and agrees with the extracted streams.

#include "svp/package/package_writer.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/svpi_validator.hpp"
#include "svp/validation/validator.hpp"

#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

namespace {

using Json = nlohmann::json;

std::size_t undecodable_audio_errors(const svp::validation::ValidationReport& report) {
  return static_cast<std::size_t>(
      std::count_if(report.errors.begin(), report.errors.end(), [](const auto& finding) {
        return finding.code == svp::validation::kCodeMediaInvalidUndecodableAudio;
      }));
}

// What the validator says about the list in a skeleton package holding
// `audio`, and in a sidecar of the same files. The files hold an observation
// section (`semantic`) or none.
std::size_t findings_for(const Json& audio, bool semantic) {
  const auto root = std::filesystem::temp_directory_path() / "svp-undecodable-audio-validation";
  std::filesystem::remove_all(root);
  const auto staging = root / "staging";
  std::filesystem::create_directories(staging / "media" / "audio");
  std::ofstream(staging / "media" / "audio" / "audio_absence.json") << audio.dump();
  if (semantic) {
    std::filesystem::create_directories(staging / "transcript");
    std::ofstream(staging / "transcript" / "words.jsonl") << "";
  }
  const Json manifest = {{"svp_version", "1.0-rc.2"},
                         {"package_id", "svp_test_undecodable_audio"},
                         {"created_utc", "2026-12-15T00:00:00Z"},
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
  const std::size_t errors =
      undecodable_audio_errors(svp::validation::validate_package(package, options));

  const auto sidecar = root / "test.svpi";
  std::filesystem::copy_file(package, sidecar);
  svp::validation::SvpiValidatorOptions sidecar_options;
  sidecar_options.validation_codes_path = options.validation_codes_path;
  sidecar_options.registry_root_path = options.registry_root_path;
  sidecar_options.schema_root_path = options.schema_root_path;
  assert(undecodable_audio_errors(
             svp::validation::validate_svpi_package(sidecar, sidecar_options)) == errors);
  std::filesystem::remove_all(root);
  return errors;
}

// The list is checked whatever else the files hold.
std::size_t findings_for(const Json& audio) {
  const std::size_t errors = findings_for(audio, true);
  assert(findings_for(audio, false) == errors);
  return errors;
}

// Two extracted streams and one undecodable one between them.
Json valid_audio() {
  return {{"source_audio_present", true},
          {"source_audio_stream_count", 3},
          {"original_audio_stream_ids", {"astream_0001", "astream_0003"}},
          {"undecodable_audio_streams",
           Json::array({{{"source_audio_stream_id", "astream_0002"},
                         {"source_stream_index", 2},
                         {"codec_name", "some_codec"},
                         {"channels", 4},
                         {"sample_rate", 48000}}})}};
}

void test_a_list_that_agrees_passes() {
  assert(findings_for(valid_audio()) == 0);
  Json none = valid_audio();
  none.erase("undecodable_audio_streams");
  assert(findings_for(none) == 0);
}

void test_the_list_has_entries_of_the_schema() {
  for (const Json& list : {Json::array(), Json::object(), Json(nullptr), Json("astream_0002")}) {
    Json audio = valid_audio();
    audio["undecodable_audio_streams"] = list;
    assert(findings_for(audio) > 0);
  }
  Json audio = valid_audio();
  audio["undecodable_audio_streams"][0]["codec_name"] = 7;
  assert(findings_for(audio) > 0);
  audio = valid_audio();
  audio["undecodable_audio_streams"][0].erase("source_audio_stream_id");
  assert(findings_for(audio) > 0);
}

void test_the_list_agrees_with_the_extracted_streams() {
  Json audio = valid_audio();
  audio["original_audio_stream_ids"][1] = "astream_0002";
  assert(findings_for(audio) > 0);

  audio = valid_audio();
  audio["source_audio_stream_count"] = 2;
  assert(findings_for(audio) > 0);

  audio = valid_audio();
  audio["source_audio_present"] = false;
  assert(findings_for(audio) > 0);

  for (const char* field :
       {"source_audio_present", "source_audio_stream_count", "original_audio_stream_ids"}) {
    audio = valid_audio();
    audio.erase(field);
    assert(findings_for(audio) > 0);
  }

  for (const Json& no_id : {Json(nullptr), Json("microphone")}) {
    audio = valid_audio();
    audio["original_audio_stream_ids"][1] = no_id;
    assert(findings_for(audio) > 0);
  }

  audio = valid_audio();
  audio["original_audio_stream_ids"] = Json::array();
  audio["source_audio_stream_count"] = 1;
  assert(findings_for(audio) > 0);
}

void test_each_stream_is_listed_once() {
  Json extracted_twice = valid_audio();
  extracted_twice["original_audio_stream_ids"][1] = extracted_twice["original_audio_stream_ids"][0];
  assert(findings_for(extracted_twice) > 0);

  for (const char* repeated : {"source_audio_stream_id", "source_stream_index"}) {
    Json audio = valid_audio();
    Json second = {{"source_audio_stream_id", "astream_0004"}, {"source_stream_index", 4}};
    second[repeated] = audio["undecodable_audio_streams"][0][repeated];
    audio["undecodable_audio_streams"].push_back(second);
    audio["source_audio_stream_count"] = 4;
    assert(findings_for(audio) > 0);
  }
}

}  // namespace

int main() {
  test_a_list_that_agrees_passes();
  test_the_list_has_entries_of_the_schema();
  test_the_list_agrees_with_the_extracted_streams();
  test_each_stream_is_listed_once();
  return 0;
}
