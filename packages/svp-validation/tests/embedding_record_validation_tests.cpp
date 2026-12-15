// RC2 §16.2.1, §16.2.2 and §23.6 rules 2-4: embedding rows, their blocks
// and vectors, and references in both directions.

#include "embedding_test_package.hpp"

#include "block_stream_validation.hpp"
#include "digest_hex.hpp"
#include "embedding_record_validation.hpp"
#include "embedding_records.hpp"
#include "embedding_vector_reader.hpp"
#include "svp/blocks/block_writer.hpp"
#include "svp/models/reference_model_set.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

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

void test_every_set_needs_its_model_record() {
  const std::string sets_path = "/embeddings/embedding_sets.json";
  const auto with_model_hashes = [](std::vector<nlohmann::json> records) {
    return [records](const fs::path& staging) {
      write_jsonl(staging / "provenance" / "model_hashes.jsonl", records);
    };
  };

  const auto absent = embedding_findings(build_and_validate(
      "model-hashes-absent", {.rows = complete_rows(), .edit_staging = [](const fs::path& staging) {
                                fs::remove(staging / "provenance" / "model_hashes.jsonl");
                              }}));
  require(has_finding(absent, kCodeEmbeddingRecordInvalid, sets_path),
          "an absent model_hashes.jsonl leaves every set without its model record");

  auto records = model_hash_records();
  records.pop_back();
  const auto missing = embedding_findings(build_and_validate(
      "model-record-missing", {.rows = complete_rows(), .edit_staging = with_model_hashes(records)}));
  require(has_finding(missing, kCodeEmbeddingRecordInvalid, sets_path),
          "a set whose bundle has no model record is invalid");

  records = model_hash_records();
  records.front()["bundle_blake3"] = "blake3:" + std::string(64, 'c');
  const auto digest = embedding_findings(build_and_validate(
      "model-record-digest", {.rows = complete_rows(), .edit_staging = with_model_hashes(records)}));
  require(has_finding(digest, kCodeEmbeddingRecordInvalid, sets_path),
          "a model record whose bundle digest differs from the set is invalid");

  records = model_hash_records();
  records.front()["id"] = "model_other";
  const auto id = embedding_findings(build_and_validate(
      "model-record-id", {.rows = complete_rows(), .edit_staging = with_model_hashes(records)}));
  require(has_finding(id, kCodeEmbeddingRecordInvalid, sets_path),
          "a model record whose canonical id differs from the set is invalid");
}

void test_blocks_without_rows_are_invalid() {
  const std::string blocks_path = "/embeddings/embeddings.blocks.svpez";
  const auto keep_rows = [](std::size_t count) {
    return [count](const fs::path& staging) {
      const auto path = staging / svp::package::kEmbeddingIndexPath;
      auto records = read_jsonl(path);
      records.resize(count);
      write_jsonl(path, records);
    };
  };

  require(!has_finding(embedding_findings(build_and_validate("blocks-empty", {})),
                       kCodeEmbeddingRecordInvalid, blocks_path),
          "an empty index with an empty block stream has no unreferenced block");

  require(has_finding(embedding_findings(build_and_validate(
                          "blocks-empty-index",
                          {.rows = complete_rows(), .edit_after_index = keep_rows(0)})),
                      kCodeEmbeddingRecordInvalid, blocks_path),
          "an empty index over a nonempty block stream is invalid");

  require(has_finding(embedding_findings(build_and_validate(
                          "blocks-one-row-dropped",
                          {.rows = complete_rows(), .edit_after_index = keep_rows(1)})),
                      kCodeEmbeddingRecordInvalid, blocks_path),
          "a block whose row was removed is invalid");
}

bool has_row_finding(const std::vector<ValidationFinding>& findings, std::string_view code) {
  return std::any_of(findings.begin(), findings.end(), [&](const ValidationFinding& finding) {
    return finding.code == code && finding.path.starts_with(kIndexPath + ":");
  });
}

// RC2 §23.6: the broken block is the defect, not the rows of blocks the
// traversal could not reach because of it.
void test_rows_after_a_broken_block_are_not_blamed() {
  const auto findings_beside = [](std::size_t broken, std::uint64_t first_offset_change) {
    const auto report = build_and_validate(
        "rows-broken-block",
        {.rows = complete_rows(), .edit_after_index = [&](const fs::path& staging) {
           const auto path = staging / svp::package::kEmbeddingIndexPath;
           auto records = read_jsonl(path);
           break_block(staging / svp::package::kEmbeddingBlocksPath,
                       records.at(broken).at("block_offset"));
           auto& offset = records.front()["block_offset"];
           offset = offset.get<std::uint64_t>() + first_offset_change;
           write_jsonl(path, records);
         }});
    require(std::any_of(report.errors.begin(), report.errors.end(),
                        [](const ValidationFinding& finding) {
                          return finding.code == kCodeInvalidBlockHeader;
                        }),
            "a broken block has a finding");
    return embedding_findings(report);
  };
  require(!has_row_finding(findings_beside(0, 0), kCodeEmbeddingRecordInvalid),
          "rows of blocks after a broken one have no finding");
  require(has_row_finding(findings_beside(1, 1), kCodeEmbeddingRecordInvalid),
          "a row that names no block before a broken one has a finding");
}

void test_sets_use_the_contract_of_their_model_and_kind() {
  const std::string sets_path = "/embeddings/embedding_sets.json";

  auto shot_in_crop_set = shot_keyframe_row();
  shot_in_crop_set.row.set_id = crop_set().id;
  const auto wrong_kind = embedding_findings(build_and_validate(
      "contract-wrong-kind", {.rows = {text_observation_row(), shot_in_crop_set},
                              .sets = {text_set(), crop_set()}}));
  require(has_row_finding(wrong_kind, kCodeEmbeddingRecordInvalid),
          "a keyframe row in a crop-fit set uses the wrong contract for its kind");
  require(!has_finding(wrong_kind, kCodeEmbeddingRecordInvalid, sets_path),
          "the crop-fit set itself names a valid contract");

  const auto unknown = embedding_findings(build_and_validate(
      "contract-unknown",
      {.rows = complete_rows(), .edit_staging = [](const fs::path& staging) {
         const auto path = staging / svp::package::kEmbeddingSetsPath;
         std::ifstream input(path);
         auto sets = nlohmann::json::parse(input);
         input.close();
         for (auto& set : sets["sets"]) {
           if (set["id"] == vision_set().id) {
             set["preprocessing_id"] = "nomic_vision_v1_5_unknown_v1";
           }
         }
         std::ofstream(path, std::ios::trunc) << sets.dump(2);
       }}));
  require(has_finding(unknown, kCodeEmbeddingRecordInvalid, sets_path),
          "a preprocessing_id that names no contract of the model is invalid");

  auto narrow_vision = vision_set();
  narrow_vision.dimension = vision_set().dimension / 2;
  auto narrow_shot = shot_keyframe_row();
  narrow_shot.vector = unit_vector(narrow_vision.dimension, 2);
  const auto mismatch = embedding_findings(build_and_validate(
      "contract-output", {.rows = {text_observation_row(), narrow_shot},
                          .sets = {text_set(), narrow_vision}}));
  require(has_finding(mismatch, kCodeEmbeddingRecordInvalid, sets_path),
          "a set whose dimension differs from its contract's output is invalid");
}

// What record validation would decode of `package`: the float32 bytes of every
// row it gave a slot.
std::size_t decoded_bytes(const fs::path& package) {
  const fs::path spec = fs::path{SVP_SOURCE_DIR} / "spec";
  const auto registry =
      load_validation_code_registry(spec / "registries" / "validation-codes.json");
  const auto models =
      svp::models::load_reference_model_set(spec / "registries" / "reference-model-set.json");
  const auto layout = svp::package::read_package_layout(package);
  require(layout.has_value(), "package layout");
  ValidationReport report;
  const auto blocks =
      add_embedding_block_stream_findings(report, registry, package, layout.value());
  auto records = read_embedding_records(report, registry, package, layout.value(),
                                        load_embedding_schemas(spec / "schemas"));
  add_embedding_record_findings(report, registry, package, blocks, models, records);
  std::size_t bytes = 0;
  for (const auto& row : records.rows) {
    require(row.slot.has_value() || !row.vector_digest.has_value(),
            "a row without a slot has no decoded vector");
    if (row.slot.has_value()) bytes += std::size_t{row.block->extent_1} * kFloat32Bytes;
  }
  return bytes;
}

// Adds one block of `slots` vectors of `dimension` values to the stream and
// `rows` copies of the keyframe row that all name its slot 0. The vectors are
// unit vectors, so nothing but the mapping is wrong with them.
std::function<void(const fs::path&)> with_crowded_block(std::uint32_t slots,
                                                        std::uint32_t dimension, int rows) {
  return [=](const fs::path& staging) {
    const auto blocks_path = staging / svp::package::kEmbeddingBlocksPath;
    std::vector<float> values(std::size_t{slots} * dimension);
    for (std::size_t slot = 0; slot < slots; ++slot) values[slot * dimension] = 1.0F;
    svp::blocks::BlockWriteSpec spec;
    spec.block_type = svp::blocks::BlockType::embedding;
    spec.extent_0 = slots;
    spec.extent_1 = dimension;
    spec.extent_2 = 1;
    spec.dtype = svp::blocks::DType::float32;
    spec.start_frame = std::numeric_limits<std::uint64_t>::max();
    std::vector<std::byte> block;
    const auto written =
        svp::blocks::write_block(block, spec, reinterpret_cast<const std::byte*>(values.data()),
                                 values.size() * sizeof(float));
    const auto offset = fs::file_size(blocks_path);
    std::ofstream(blocks_path, std::ios::binary | std::ios::app)
        .write(reinterpret_cast<const char*>(block.data()),
               static_cast<std::streamsize>(block.size()));
    const auto index_path = staging / svp::package::kEmbeddingIndexPath;
    auto records = read_jsonl(index_path);
    const auto keyframe = records.back();
    for (int row = 0; row < rows; ++row) {
      auto record = keyframe;
      record["id"] = keyframe.at("id").get<std::string>() + "_" + std::to_string(row);
      record["input_ref"] = "shot_9" + std::to_string(row);
      record["vector_index"] = 0;
      record["block_offset"] = offset;
      record["payload_offset"] = offset + svp::blocks::kBlockHeaderSize;
      record["block_length"] = written.block_length;
      record["uncompressed_size"] = written.uncompressed_size;
      record["compressed_size"] = written.compressed_size;
      record["payload_blake3"] = digest_hex(written.payload_blake3);
      record["block_blake3"] = digest_hex(written.header_blake3);
      records.push_back(record);
    }
    write_jsonl(index_path, records);
  };
}

// Gives the keyframe set, and every row in it, another dimension.
void declare_keyframe_dimension(const fs::path& staging, std::uint32_t dimension) {
  const auto sets_path = staging / svp::package::kEmbeddingSetsPath;
  std::ifstream input(sets_path);
  auto sets = nlohmann::json::parse(input);
  input.close();
  for (auto& set : sets["sets"]) {
    if (set["id"] == vision_set().id) set["dimension"] = dimension;
  }
  std::ofstream(sets_path, std::ios::trunc) << sets.dump(2);
  const auto index_path = staging / svp::package::kEmbeddingIndexPath;
  auto records = read_jsonl(index_path);
  for (auto& record : records) {
    if (record["embedding_set_id"] == vision_set().id) {
      record["dim"] = dimension;
      record["dimension"] = dimension;
    }
  }
  write_jsonl(index_path, records);
}

// However many rows name a block and however large it claims to be, what is
// decoded is at most one contract vector per row that has its own slot.
void test_only_meaningful_vectors_are_decoded() {
  constexpr int kRows = 60;
  constexpr std::uint32_t kWide = 1U << 20U;
  const std::uint32_t dimension = vision_set().dimension;
  const std::size_t vector_bytes = std::size_t{dimension} * kFloat32Bytes;

  const BuiltPackage complete{"decode-complete", {.rows = complete_rows()}};
  require(decoded_bytes(complete.package()) == 2 * vector_bytes,
          "every row of a valid package is decoded");

  const auto expect = [&](const std::string& name, std::size_t vectors,
                          std::function<void(const fs::path&)> edit) {
    const BuiltPackage built{name, {.rows = complete_rows(), .edit_after_index = std::move(edit)}};
    require(decoded_bytes(built.package()) == vectors * vector_bytes,
            name + " decodes " + std::to_string(vectors) + " vectors");
    require(has_row_finding(embedding_findings(built.validate()), kCodeEmbeddingRecordInvalid),
            name + " is reported");
  };
  expect("decode-reused-slot", 3, with_crowded_block(1, dimension, kRows));
  expect("decode-reused-slot-of-a-large-block", 3,
         with_crowded_block(kWide / dimension, dimension, kRows));
  expect("decode-another-dimension", 2, with_crowded_block(1, kWide, kRows));
  // The set, its rows and the block agree, but not with the set's contract;
  // the fixture's own keyframe block then has another dimension than its set.
  expect("decode-another-dimension-than-the-contract", 1, [&](const fs::path& staging) {
    with_crowded_block(1, kWide, kRows)(staging);
    declare_keyframe_dimension(staging, kWide);
  });
}

// The slots asked for are visited once each, in order, one vector at a time.
void test_slots_are_read_one_vector_at_a_time() {
  constexpr std::uint32_t kSlots = 5'000;
  const std::uint32_t dimension = vision_set().dimension;
  const BuiltPackage built{"decode-slots",
                           {.rows = complete_rows(),
                            .edit_after_index = with_crowded_block(kSlots, dimension, 1)}};
  const fs::path spec = fs::path{SVP_SOURCE_DIR} / "spec";
  const auto registry =
      load_validation_code_registry(spec / "registries" / "validation-codes.json");
  const auto layout = svp::package::read_package_layout(built.package());
  require(layout.has_value(), "package layout");
  ValidationReport report;
  const auto blocks =
      add_embedding_block_stream_findings(report, registry, built.package(), layout.value());
  const auto first = blocks.blocks.begin()->first;
  const auto last = blocks.blocks.rbegin()->first;
  const std::set<EmbeddingSlot> wanted{{first, 0}, {last, 1}, {last, 2}, {last, kSlots - 1}};
  std::vector<EmbeddingSlot> visited;
  read_embedding_slots(
      built.package(), blocks, wanted,
      [&](const EmbeddingSlot& slot, std::span<const std::byte> bytes) {
        visited.push_back(slot);
        const auto values = decode_little_endian_float32(bytes);
        require(values.size() == dimension, "a visit holds one vector");
        require(slot.block_offset == first || values.front() == 1.0F,
                "and it is the vector of its slot");
      },
      [](const EmbeddingSlot&, const std::string& message) {
        throw std::runtime_error("unreadable slot: " + message);
      });
  require(visited == std::vector<EmbeddingSlot>(wanted.begin(), wanted.end()),
          "every slot asked for is visited once, in order");
}

}  // namespace

int main() {
  try {
    test_complete_package_has_no_embedding_findings();
    test_row_naming_no_source_is_unresolved();
    test_row_disagreeing_with_its_source_is_unresolved();
    test_bad_vectors_are_invalid_records();
    test_record_field_disagreement_is_invalid();
    test_every_set_needs_its_model_record();
    test_blocks_without_rows_are_invalid();
    test_rows_after_a_broken_block_are_not_blamed();
    test_sets_use_the_contract_of_their_model_and_kind();
    test_only_meaningful_vectors_are_decoded();
    test_slots_are_read_one_vector_at_a_time();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
