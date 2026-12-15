// RC2 §16.2.3, §16.2.4, §16.2.9 and §23.6 rule 5: required embedding
// coverage, recorded omissions, legacy packages and phased activation.

#include "embedding_test_package.hpp"

#include "embedding_coverage_activation.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_coverage_validation.hpp"
#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/validation/code_registry.hpp"

#include <fstream>
#include <iostream>

namespace {

using namespace svp::validation;
using namespace svp::validation::test;
namespace fs = std::filesystem;

const std::string kIndexPath = "/embeddings/embeddings.index.jsonl";
const std::string kCoverageCategoryPath = "/provenance/embedding_coverage.json#/categories/";

EmbeddingCoverageActivation every_category_active() {
  EmbeddingCoverageActivation activation;
  for (const auto& info : svp::package::embedding_coverage_categories()) {
    activation.active_categories.insert(info.category);
  }
  return activation;
}

nlohmann::json read_schema(const std::string& name) {
  std::ifstream input(fs::path{SVP_SOURCE_DIR} / "spec" / "schemas" / name);
  return nlohmann::json::parse(input);
}

// Coverage findings of `package` when `activation`'s categories are enforced.
std::vector<ValidationFinding> coverage_findings_with(
    const fs::path& package, const EmbeddingCoverageActivation& activation) {
  const auto layout = svp::package::read_package_layout(package);
  require(layout.has_value(), "package layout");
  const EmbeddingSchemas schemas{
      .embedding_set = read_schema("embedding-set.schema.json"),
      .embedding_index_record = read_schema("embedding-index-record.schema.json"),
      .embedding_coverage = read_schema("embedding-coverage.schema.json"),
      .transcript_chunk_record = read_schema("transcript-chunk-record.schema.json"),
  };
  const auto registry = load_validation_code_registry(fs::path{SVP_SOURCE_DIR} / "spec" /
                                                      "registries" / "validation-codes.json");
  ValidationReport report;
  EmbeddingSourceLayers layers{package, layout.value()};
  const auto records = read_embedding_records(report, registry, package, layout.value(), schemas);
  const auto coverage = read_embedding_coverage_record(report, registry, package, layout.value(),
                                                       schemas.embedding_coverage);
  add_embedding_coverage_findings(report, registry, records, layers, coverage, schemas,
                                  activation);
  return embedding_findings(report);
}

// Coverage findings of `package` once every category is enforced, as after
// the last delivery phase (RC2 §16.2.4 rule 6).
std::vector<ValidationFinding> coverage_findings_with_every_category(const fs::path& package) {
  return coverage_findings_with(package, every_category_active());
}

void test_missing_vectors_of_an_active_category_fail() {
  const auto findings = embedding_findings(
      build_and_validate("missing-shot", {.rows = {text_observation_row()}}));
  require(has_finding(findings, kCodeEmbeddingRequiredCoverageMissing, kIndexPath + "#shot_keyframe"),
          "a shot without its keyframe vector is missing coverage");
  require(!has_finding(findings, kCodeEmbeddingRequiredCoverageMissing,
                       kIndexPath + "#visible_text"),
          "the covered category reports nothing");
}

void test_legacy_package_expects_every_active_category() {
  const auto findings = embedding_findings(build_and_validate("legacy-empty", {}));
  require(has_finding(findings, kCodeEmbeddingRequiredCoverageMissing, kIndexPath + "#visible_text"),
          "a legacy package without text vectors is missing coverage");
  require(has_finding(findings, kCodeEmbeddingRequiredCoverageMissing,
                      kIndexPath + "#shot_keyframe"),
          "a legacy package without keyframe vectors is missing coverage");
}

void test_inactive_category_is_not_enforced_yet() {
  const auto write_scene = [](const fs::path& staging) {
    write_jsonl(staging / "timeline" / "scenes.jsonl",
                {{{"id", "scene_000001"}, {"start_us", 0}, {"end_us", kTextRegionEndUs}}});
  };
  BuiltPackage package{"scene-without-vectors",
                       {.rows = complete_rows(), .edit_staging = write_scene}};
  EmbeddingCoverageActivation before_scenes = every_category_active();
  before_scenes.active_categories.erase(svp::package::EmbeddingCoverageCategory::scene_text);
  before_scenes.active_categories.erase(svp::package::EmbeddingCoverageCategory::scene_visual);
  const auto unenforced = coverage_findings_with(package.package(), before_scenes);
  require(!has_finding(unenforced, kCodeEmbeddingRequiredCoverageMissing,
                       kIndexPath + "#scene_visual") &&
              !has_finding(unenforced, kCodeEmbeddingRequiredCoverageMissing,
                           kIndexPath + "#scene_text"),
          "a scene without vectors is not enforced before its phase");
  require(has_finding(coverage_findings_with_every_category(package.package()),
                      kCodeEmbeddingRequiredCoverageMissing, kIndexPath + "#scene_visual"),
          "the same scene is missing coverage once every category is enforced");
}

void test_recorded_omission_is_info_until_the_record_is_removed() {
  const std::map<std::string, std::string> omitted{
      {"transcript_chunk", "--transcript-chunk-embeddings"}};
  const auto remove_chunk_layer = [](const fs::path& staging) {
    fs::remove(staging / svp::package::kTranscriptChunksPath);
  };
  BuiltPackage recorded{"omitted-recorded",
                        {.rows = complete_rows(),
                         .coverage = coverage_record(omitted),
                         .edit_staging = remove_chunk_layer}};
  const auto findings = embedding_findings(recorded.validate());
  require(has_finding(findings, kCodeEmbeddingOmittedByRequest,
                      kCoverageCategoryPath + "transcript_chunk"),
          "a recorded omission is reported as info");
  require(findings.size() == 1, "a recorded omission is the only embedding finding");
  require(!has_finding(coverage_findings_with_every_category(recorded.package()),
                       kCodeEmbeddingRequiredCoverageMissing, kIndexPath + "#transcript_chunk"),
          "a recorded omission expects no vectors once every category is enforced");

  // A transcript with a word, so the legacy package has a chunk to cover.
  const auto write_word = [](const fs::path& staging) {
    write_jsonl(staging / "transcript" / "words.jsonl",
                {{{"id", "word_000001"}, {"text", "total"}, {"start_us", 0}, {"end_us", 400'000}}});
  };
  BuiltPackage removed{"omitted-removed", {.rows = complete_rows(), .edit_staging = write_word}};
  require(has_finding(coverage_findings_with_every_category(removed.package()),
                      kCodeEmbeddingRequiredCoverageMissing, kIndexPath + "#transcript_chunk"),
          "without the record the transcript chunks are missing coverage");
}

void test_output_for_an_omitted_category_is_invalid() {
  const auto write_chunk = [](const fs::path& staging) {
    write_jsonl(staging / svp::package::kTranscriptChunksPath,
                {{{"id", "chunk_000001_000002"}, {"start_us", 0}, {"end_us", kTextRegionEndUs}}});
  };
  const auto findings = embedding_findings(build_and_validate(
      "omitted-with-output",
      {.rows = complete_rows(),
       .coverage = coverage_record({{"transcript_chunk", "--transcript-chunk-embeddings"}}),
       .edit_staging = write_chunk}));
  require(has_finding(findings, kCodeEmbeddingRecordInvalid,
                      kCoverageCategoryPath + "transcript_chunk"),
          "chunk records for an omitted category are invalid");
  require(!has_code(findings, kCodeEmbeddingOmittedByRequest),
          "a contradicted omission is not reported as info");
}

void test_invalid_coverage_record_records_no_omission() {
  auto record = coverage_record();
  record["categories"]["shot_keyframe"] = {{"state", "omitted_by_request"}};
  const auto findings = embedding_findings(
      build_and_validate("invalid-record", {.rows = {text_observation_row()}, .coverage = record}));
  require(has_code(findings, kCodeEmbeddingRecordInvalid), "the invalid record is reported");
  require(has_finding(findings, kCodeEmbeddingRequiredCoverageMissing,
                      kIndexPath + "#shot_keyframe"),
          "an invalid record does not excuse a missing keyframe vector");
}

void test_unreadable_index_reports_only_the_read_error() {
  const auto findings = embedding_findings(build_and_validate(
      "unreadable-index", {.rows = complete_rows(), .edit_after_index = [](const fs::path& staging) {
                             std::ofstream(staging / svp::package::kEmbeddingIndexPath,
                                           std::ios::trunc)
                                 << "{not json\n";
                           }}));
  require(has_finding(findings, kCodeEmbeddingRecordInvalid, kIndexPath),
          "the unreadable embedding index is reported");
  require(!has_code(findings, kCodeEmbeddingRequiredCoverageMissing),
          "an unreadable index adds no coverage findings");
}

}  // namespace

int main() {
  try {
    test_missing_vectors_of_an_active_category_fail();
    test_legacy_package_expects_every_active_category();
    test_inactive_category_is_not_enforced_yet();
    test_recorded_omission_is_info_until_the_record_is_removed();
    test_output_for_an_omitted_category_is_invalid();
    test_invalid_coverage_record_records_no_omission();
    test_unreadable_index_reports_only_the_read_error();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
