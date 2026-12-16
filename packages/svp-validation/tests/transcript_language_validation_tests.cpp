// The transcript language checks (RC2 §11.2, §23 rules 15 to 17) on packages
// and sidecars that break each rule, and on packages that must not be judged.

#include "svp/package/package_writer.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/svpi_validator.hpp"
#include "svp/validation/validator.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

const fs::path kRegistries = fs::path{SVP_SOURCE_DIR} / "spec" / "registries";

// Speech region records of a package.
const std::vector<Json> kHeardSpeech(
    1, Json{{"id", "speech_000000"}, {"start_us", 0}, {"end_us", 1000000}});
const std::vector<Json> kHeardNothing;

Json language(const std::string& primary, const std::string& mode, Json detected = Json::array()) {
  return {{"primary", primary}, {"mode", mode}, {"detected", std::move(detected)},
          {"confidence", 0.0}};
}
const Json kEnglish = language("en", "single", {"en"});
const Json kUndetermined = language("und", "undetermined");
const Json kNone = language("zxx", "none");

Json transcript(const Json& stated_language, int word_count,
                const std::optional<std::string>& asr_status = "ran", int speaker_count = 0) {
  Json value = {{"language", stated_language},
                {"word_count", word_count},
                {"speaker_count", speaker_count},
                {"diarization", {{"status", "ran"}}}};
  if (asr_status) value["asr_status"] = *asr_status;
  return value;
}

// The text of the files that hold the transcript's words and speakers.
struct SpokenRecords {
  std::string words;
  std::string speakers;
};

// `regions`: the speech region records, or nullopt to leave the file out.
fs::path write_package(const std::string& transcript_text,
                       const std::optional<std::vector<Json>>& regions,
                       const SpokenRecords& spoken = {}) {
  const fs::path root = fs::temp_directory_path() / "svp-transcript-language-validation-tests";
  fs::remove_all(root);
  const fs::path staging = root / "staging";
  fs::create_directories(staging / "transcript");
  std::ofstream(staging / "transcript" / "transcript.json") << transcript_text;
  std::ofstream(staging / "transcript" / "words.jsonl") << spoken.words;
  std::ofstream(staging / "transcript" / "speakers.jsonl") << spoken.speakers;
  if (regions) {
    std::ofstream output(staging / "transcript" / "speech_regions.jsonl");
    for (const Json& record : *regions) {
      // A string stands for a line that is not a record.
      output << (record.is_string() ? record.get<std::string>() : record.dump()) << "\n";
    }
  }
  const Json manifest = {{"svp_version", "1.0-rc.2"},
                         {"package_id", "svp_test_transcript_language"},
                         {"created_utc", "2026-12-15T00:00:00Z"},
                         {"primary_media_id", "media_000001"},
                         {"timebase",
                          {{"unit", "microseconds"},
                           {"origin", "primary_presentation_start"},
                           {"source_timebase_mode", "exact_rational"},
                           {"rounding", "round_half_to_even"}}}};
  const bool written =
      svp::package::write_package_skeleton(root / "test.svp", staging, "", manifest);
  assert(written);
  return root / "test.svp";
}

std::vector<std::string> paths_of(const svp::validation::ValidationReport& report) {
  std::vector<std::string> paths;
  for (const auto* bucket : {&report.errors, &report.warnings, &report.infos}) {
    for (const auto& finding : *bucket) {
      if (finding.code == svp::validation::kCodeTranscriptLanguageInvalid) {
        assert(bucket == &report.errors);
        paths.push_back(finding.path);
      }
    }
  }
  return paths;
}

std::vector<std::string> language_findings(const std::string& transcript_text,
                                           const std::optional<std::vector<Json>>& regions,
                                           const SpokenRecords& spoken = {}) {
  const fs::path package = write_package(transcript_text, regions, spoken);
  const auto paths = paths_of(svp::validation::validate_package(
      package, {.validation_codes_path = kRegistries / "validation-codes.json"}));
  // A sidecar of the same records is judged the same.
  const fs::path sidecar = fs::path(package).replace_extension(".svpi");
  fs::copy_file(package, sidecar);
  const auto sidecar_paths = paths_of(svp::validation::validate_svpi_package(
      sidecar, {.validation_codes_path = kRegistries / "validation-codes.json"}));
  assert(paths == sidecar_paths);
  fs::remove_all(package.parent_path());
  return paths;
}

bool is_valid(const Json& value, const std::optional<std::vector<Json>>& regions) {
  return language_findings(value.dump(), regions).empty();
}

void test_valid_transcripts_pass() {
  assert(is_valid(transcript(kUndetermined, 0), kHeardSpeech));
  assert(is_valid(transcript(kUndetermined, 0, "ran", 1), kHeardSpeech));
  assert(is_valid(transcript(kNone, 0), kHeardNothing));
  assert(is_valid(transcript(kUndetermined, 0, "blocked"), kHeardNothing));
  assert(is_valid(transcript(language("en", "mixed", {"en", "yue"}), 2), kHeardSpeech));
  // Words, and no speech region records: not a violation.
  assert(is_valid(transcript(kEnglish, 2, "ran", 1), kHeardNothing));
}

void test_rule_15_needs_a_whole_language_object() {
  Json without = transcript(kEnglish, 2);
  without.erase("language");
  assert(!is_valid(without, kHeardNothing));
  without["language"] = "en";
  assert(!is_valid(without, kHeardNothing));

  const std::vector<std::pair<std::string, std::vector<Json>>> broken{
      {"primary", {nullptr, 1, "", "English", "EN"}},
      {"detected", {nullptr, "en", Json::array({1}), Json::array({"English"})}},
      {"mode", {nullptr, 1, "", "unknown"}},
      {"confidence", {nullptr, "0.5", -0.1, 1.1, true}}};
  for (const auto& [field, values] : broken) {
    Json missing = transcript(kEnglish, 2);
    missing["language"].erase(field);
    const std::string path = "/transcript/transcript.json/language/" + field;
    assert(language_findings(missing.dump(), kHeardNothing) ==
           std::vector<std::string>{path});
    for (const Json& value : values) {
      Json changed = transcript(kEnglish, 2);
      changed["language"][field] = value;
      assert(language_findings(changed.dump(), kHeardNothing) ==
             std::vector<std::string>{path});
    }
  }
  assert(!language_findings("{not json", kHeardNothing).empty());
  assert(!language_findings("[]", kHeardNothing).empty());
}

void test_rule_16_speech_without_words_is_undetermined() {
  for (const Json& wrong : {kEnglish, kNone, language("und", "single"), language("en", "undetermined")}) {
    assert(language_findings(transcript(wrong, 0).dump(), kHeardSpeech).size() == 1);
  }
}

void test_rule_17_no_speech_is_no_linguistic_content() {
  for (const Json& wrong : {kEnglish, kUndetermined, language("zxx", "single"), language("en", "none")}) {
    assert(language_findings(transcript(wrong, 0).dump(), kHeardNothing).size() == 1);
  }
  // §11.2: no words and no speakers, whether or not the status is stated.
  for (const auto& status : {std::optional<std::string>{"ran"}, std::optional<std::string>{}}) {
    assert(!is_valid(transcript(kNone, 2, status), kHeardNothing));
    assert(!is_valid(transcript(kNone, 0, status, 1), kHeardNothing));
  }
}

// A processing failure is not evidence that nobody spoke.
void test_transcript_that_did_not_complete_never_claims_no_speech() {
  for (const char* status : {"blocked", "planned"}) {
    assert(!is_valid(transcript(kNone, 0, status), kHeardNothing));
    assert(is_valid(transcript(kUndetermined, 0, status), kHeardNothing));
    assert(is_valid(transcript(kUndetermined, 0, status), kHeardSpeech));
  }
}

void test_unstated_records_are_not_assumed() {
  // An older package without a status: what it heard is unknown.
  for (const Json& stated : {kEnglish, kUndetermined, kNone}) {
    assert(is_valid(transcript(stated, 0, std::nullopt), kHeardSpeech));
    assert(is_valid(transcript(stated, 0, std::nullopt), kHeardNothing));
  }
}

// What the transcript counts does not hide what the package holds.
void test_the_records_decide_with_the_counts() {
  const std::string record = R"({"id":"record"})" "\n";
  const std::string none = transcript(kNone, 0).dump();
  assert(language_findings(none, kHeardNothing, {.words = record, .speakers = ""}) ==
         std::vector<std::string>{"/transcript/words.jsonl"});
  assert(language_findings(none, kHeardNothing, {.words = "", .speakers = record}) ==
         std::vector<std::string>{"/transcript/speakers.jsonl"});
  // Without a count the word records tell whether there are words.
  Json uncounted = transcript(kEnglish, 0);
  uncounted.erase("word_count");
  assert(!is_valid(uncounted, kHeardNothing));
  assert(language_findings(uncounted.dump(), kHeardNothing, {.words = record, .speakers = ""}).empty());
}

// Nothing else says whether anyone was heard.
void test_wordless_transcript_needs_the_speech_region_file() {
  for (const Json& stated : {kUndetermined, kNone}) {
    assert(language_findings(transcript(stated, 0).dump(), std::nullopt) ==
           std::vector<std::string>{"/transcript/speech_regions.jsonl"});
  }
  assert(language_findings(transcript(kEnglish, 0).dump(), std::nullopt).size() == 2);
  assert(is_valid(transcript(kEnglish, 2, "ran", 1), std::nullopt));
  assert(is_valid(transcript(kUndetermined, 0, "blocked"), std::nullopt));
}

void test_unreadable_records_are_reported() {
  const std::string damaged = "{broken\n";
  const std::vector<Json> damaged_regions{Json(damaged)};
  for (const Json& stated : {kUndetermined, kNone}) {
    assert(language_findings(transcript(stated, 0).dump(), damaged_regions) ==
           std::vector<std::string>{"/transcript/speech_regions.jsonl"});
  }
  assert(language_findings(transcript(kNone, 0).dump(), kHeardNothing,
                           {.words = damaged, .speakers = ""}) ==
         std::vector<std::string>{"/transcript/words.jsonl"});
}

// A requested single speaker is not missing from audio nobody speaks in.
void test_no_speakers_without_speech_is_not_missing_diarization() {
  const auto unavailable = [](const Json& stated_language) {
    Json value = transcript(stated_language, 0);
    value["diarization"]["status"] = "user_declared_single_speaker";
    const fs::path package = write_package(value.dump(), kHeardNothing);
    const auto report = svp::validation::validate_package(
        package, {.validation_codes_path = kRegistries / "validation-codes.json"});
    fs::remove_all(package.parent_path());
    return std::any_of(report.errors.begin(), report.errors.end(), [](const auto& finding) {
      return finding.code == svp::validation::kCodeDiarizationUnavailable;
    });
  };
  assert(!unavailable(kNone));
  assert(unavailable(kUndetermined));
  assert(unavailable({{"primary", 1}}));
  assert(unavailable("zxx"));
}

}  // namespace

int main() {
  test_valid_transcripts_pass();
  test_rule_15_needs_a_whole_language_object();
  test_rule_16_speech_without_words_is_undetermined();
  test_rule_17_no_speech_is_no_linguistic_content();
  test_transcript_that_did_not_complete_never_claims_no_speech();
  test_unstated_records_are_not_assumed();
  test_the_records_decide_with_the_counts();
  test_wordless_transcript_needs_the_speech_region_file();
  test_unreadable_records_are_reported();
  test_no_speakers_without_speech_is_not_missing_diarization();
  std::cout << "transcript language validation tests passed\n";
  return 0;
}
