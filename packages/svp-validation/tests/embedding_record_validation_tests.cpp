// RC2 §16.2.1, §16.2.2 and §23.6 rules 2-4: embedding rows, their blocks
// and vectors, and references in both directions.

#include "embedding_test_package.hpp"

#include "svp/package/embedding_record_id.hpp"
#include "svp/validation/code_registry.hpp"

#include <cmath>
#include <iostream>
#include <limits>

namespace {

using namespace svp::validation;
using namespace svp::validation::test;
namespace fs = std::filesystem;

const std::string kIndexPath = "/embeddings/embeddings.index.jsonl";

void test_complete_package_has_no_embedding_findings() {
  const auto legacy = embedding_findings(build_and_validate("complete-legacy", {.rows = complete_rows()}));
  require(legacy.empty(), "a complete legacy package has no embedding findings");

  const auto recorded = embedding_findings(build_and_validate(
      "complete-recorded", {.rows = complete_rows(), .coverage = coverage_record()}));
  require(recorded.empty(), "a complete package with a coverage record has no embedding findings");
}

void test_row_naming_no_source_is_unresolved() {
  auto shot = shot_keyframe_row();
  shot.row.input_ref = "shot_000009";
  shot.row.id = svp::package::embedding_record_id(shot.row.input_kind, shot.row.input_ref);
  const auto shot_findings = embedding_findings(
      build_and_validate("unresolved-shot", {.rows = {text_observation_row(), shot}}));
  require(has_code(shot_findings, kCodeEmbeddingUnresolvedReference),
          "a shot row naming no shot is unresolved");
  require(has_finding(shot_findings, kCodeEmbeddingRequiredCoverageMissing,
                      kIndexPath + "#shot_keyframe"),
          "the real shot still lacks its vector");

  auto text = text_observation_row();
  text.row.input_ref = "text_region_000009";
  const auto text_findings = embedding_findings(
      build_and_validate("unresolved-text", {.rows = {text, shot_keyframe_row()}}));
  require(has_code(text_findings, kCodeEmbeddingUnresolvedReference),
          "a text row naming no region is unresolved");
}

void test_row_disagreeing_with_its_source_is_unresolved() {
  auto shot = shot_keyframe_row();
  std::get<svp::package::EmbeddingSample>(shot.row.time).sample_time_us = kFramePtsUs + 1;
  const auto findings = embedding_findings(
      build_and_validate("shot-time", {.rows = {text_observation_row(), shot}}));
  require(has_code(findings, kCodeEmbeddingUnresolvedReference),
          "a keyframe sampled off its designated frame time is unresolved");

  auto text = text_observation_row();
  std::get<svp::package::EmbeddingInterval>(text.row.time).end_us = kTextRegionEndUs + 1;
  const auto text_findings = embedding_findings(
      build_and_validate("text-interval", {.rows = {text, shot_keyframe_row()}}));
  require(has_code(text_findings, kCodeEmbeddingUnresolvedReference),
          "a text row whose interval differs from its region is unresolved");
}

void expect_invalid_vector(const std::string& name, VectorOverride vector) {
  const auto id = shot_keyframe_row().row.id;
  const auto findings = embedding_findings(build_and_validate(
      name, {.rows = complete_rows(), .vector_overrides = {{id, std::move(vector)}}}));
  require(has_code(findings, kCodeEmbeddingRecordInvalid), name + " is an invalid record");
}

void test_bad_vectors_are_invalid_records() {
  const auto dimension = vision_set().dimension;

  auto non_finite = unit_vector(dimension, 7);
  non_finite.front() = std::numeric_limits<float>::quiet_NaN();
  expect_invalid_vector("non-finite", {non_finite, dimension});

  auto off_norm = unit_vector(dimension, 8);
  for (float& value : off_norm) {
    value *= 2.0F;
  }
  expect_invalid_vector("wrong-norm", {off_norm, dimension});

  expect_invalid_vector("wrong-shape", {unit_vector(dimension - 1, 9), dimension - 1});
}

void test_record_field_disagreement_is_invalid() {
  const auto edit_first_record = [](const std::string& field, nlohmann::json value) {
    return [field, value](const fs::path& staging) {
      const auto path = staging / svp::package::kEmbeddingIndexPath;
      auto records = read_jsonl(path);
      records.front()[field] = value;
      write_jsonl(path, records);
    };
  };

  const auto model = embedding_findings(build_and_validate(
      "model-field",
      {.rows = complete_rows(), .edit_staging = edit_first_record("model_id", "model_other")}));
  require(has_finding(model, kCodeEmbeddingRecordInvalid, kIndexPath + ":1"),
          "a row whose model differs from its set is invalid");

  const auto ordinal = embedding_findings(build_and_validate(
      "historical-ordinal",
      {.rows = complete_rows(), .edit_after_index = edit_first_record("vector_index", 1)}));
  require(has_finding(ordinal, kCodeEmbeddingRecordInvalid, kIndexPath + ":1"),
          "a vector_index past the block's extent is a historical ordinal");

  const auto digest = embedding_findings(build_and_validate(
      "block-digest", {.rows = complete_rows(),
                       .edit_after_index = edit_first_record("block_blake3", std::string(64, '0'))}));
  require(has_finding(digest, kCodeEmbeddingRecordInvalid, kIndexPath + ":1"),
          "a row digest differing from its block header is invalid");
}

}  // namespace

int main() {
  try {
    test_complete_package_has_no_embedding_findings();
    test_row_naming_no_source_is_unresolved();
    test_row_disagreeing_with_its_source_is_unresolved();
    test_bad_vectors_are_invalid_records();
    test_record_field_disagreement_is_invalid();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
