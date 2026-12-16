#include "embedding_test_package.hpp"

#include "svp/blocks/block_writer.hpp"
#include "svp/package/binary_blocks_manifest.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/index_writer.hpp"
#include "svp/package/package_writer.hpp"
#include "svp/package/transcript_chunk_policy.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/package/vector_index_table.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/validator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <memory>
#include <random>
#include <sstream>
#include <stdexcept>

namespace svp::validation::test {
namespace fs = std::filesystem;
using svp::package::EmbeddingInputKind;

namespace {

constexpr std::array kEmbeddingCodes{
    kCodeEmbeddingRequiredCoverageMissing, kCodeEmbeddingUnresolvedReference,
    kCodeEmbeddingRecordInvalid,           kCodeEmbeddingIndexMismatch,
    kCodeEmbeddingOmittedByRequest,
};

// Reference model IDs and the contracts RC2 §16.2.2 pins for the fixture's
// input kinds (spec/registries/reference-model-set.json).
constexpr std::string_view kTextModelId = "model_nomic_embed_text_v1_5";
constexpr std::string_view kVisionModelId = "model_nomic_embed_vision_v1_5";
constexpr std::string_view kTextSearchContract = "nomic_text_v1_5_search_v1";
constexpr std::string_view kFrameStretchContract = "nomic_vision_v1_5_frame_stretch_v1";
constexpr std::string_view kCropFitContract = "nomic_vision_v1_5_crop_fit_v1";

svp::package::EmbeddingSetDescriptor set_of(const std::string& id,
                                            const std::string& modality,
                                            std::string_view model_id,
                                            std::string_view contract) {
  return {.id = id,
          .modality = modality,
          .model_id = std::string{model_id},
          .model_bundle_id = std::string{model_id} + "@bundle",
          .model_blake3 = std::string(64, 'a'),
          .model_file_blake3 = std::string(64, 'b'),
          .preprocessing_id = std::string{contract},
          .dimension = svp::package::kVectorIndexDimension};
}

const nlohmann::json kManifest = {{"svp_version", "1.0-rc.2"},
                                  {"package_id", "svp_test_embeddings"},
                                  {"created_utc", "2026-12-14T00:00:00Z"},
                                  {"primary_media_id", "media_000001"},
                                  {"timebase",
                                   {{"unit", "microseconds"},
                                    {"origin", "primary_presentation_start"},
                                    {"source_timebase_mode", "exact_rational"},
                                    {"rounding", "round_half_to_even"}}}};

void write_text(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
  require(static_cast<bool>(out), "write " + path.string());
}

void write_source_layers(const fs::path& staging) {
  write_jsonl(staging / "timeline" / "frames.jsonl",
              {{{"id", kFrameId}, {"pts_us", kFramePtsUs}}});
  write_jsonl(staging / "timeline" / "shots.jsonl",
              {{{"id", kShotId},
                {"start_frame_id", kFrameId},
                {"start_us", 0},
                {"end_us", kTextRegionEndUs}}});
  // No scenes: a readable, empty scene layer requires no scene embeddings
  // (RC2 §16.2.3 rule 1). Scene tests add their own scenes.
  write_jsonl(staging / "timeline" / "scenes.jsonl", {});
  write_jsonl(staging / "text" / "text_regions.jsonl",
              {{{"text_region_id", kTextRegionId},
                {"start_us", kTextRegionStartUs},
                {"end_us", kTextRegionEndUs}}});
  // The empty transcript's chunk layer exists and is empty.
  write_completed_empty_transcript(staging);
  write_jsonl(staging / svp::package::kTranscriptChunksPath, {});
  write_jsonl(staging / "provenance" / "model_hashes.jsonl", model_hash_records());
  write_text(staging / svp::package::kDepthIndexRecordPath, "");
  write_text(staging / svp::package::kMaskIndexRecordPath, "");
  // A completed transcript without words or speakers, of audio someone speaks
  // in: no speaker voice sources (RC2 §16.2.3 rule 1). Speaker voice tests add
  // their own speakers.
  write_text(staging / "transcript" / "transcript.json",
             nlohmann::json{{"language",
                             {{"primary", "und"},
                              {"detected", nlohmann::json::array()},
                              {"mode", "undetermined"},
                              {"confidence", 0.0}}},
                            {"asr_status", "ran"},
                            {"diarization", {{"status", "ran"}}}}
                 .dump());
  write_text(staging / "transcript" / "words.jsonl", "");
  write_text(staging / "transcript" / "speakers.jsonl", "");
  write_jsonl(staging / "transcript" / "speech_regions.jsonl",
              {{{"id", "speech_000000"}, {"start_us", 0}, {"end_us", 1'000'000}}});
  write_jsonl(staging / "text" / "text_observations.jsonl",
              {{{"text_observation_id", kTextObservationId},
                {"text_region_id", kTextRegionId},
                {"raw_text", "Total 42"},
                {"normalized_text", "total 42"}}});
  write_text(staging / "entities" / "entities.jsonl", "");
}

void commit_embeddings(const fs::path& staging,
                       const std::vector<svp::package::EmbeddingSetDescriptor>& sets,
                       const std::vector<FixtureRow>& rows) {
  svp::package::EmbeddingBlockWriter writer(staging);
  for (const auto& set : sets) {
    writer.declare_set(set);
  }
  for (const auto& fixture : rows) {
    writer.add(fixture.row, fixture.vector);
  }
  (void)writer.commit();
}

struct DatabaseDeleter {
  void operator()(sqlite3* database) const noexcept { sqlite3_close(database); }
};

void edit_index(const fs::path& staging, const std::function<void(sqlite3&)>& edit) {
  sqlite3* raw = nullptr;
  const auto path = staging / "index" / "index.sqlite";
  require(sqlite3_open_v2(path.string().c_str(), &raw, SQLITE_OPEN_READWRITE, nullptr) ==
              SQLITE_OK,
          "open staged index");
  std::unique_ptr<sqlite3, DatabaseDeleter> database{raw};
  svp::package::register_vector_index_module(*database);
  edit(*database);
}

std::string lower_hex(const std::array<std::uint8_t, 32>& digest) {
  std::string text;
  for (const std::uint8_t byte : digest) {
    text += "0123456789abcdef"[byte >> 4U];
    text += "0123456789abcdef"[byte & 0x0FU];
  }
  return text;
}

// Rewrites the block stream in record order with each row's vector, or its
// override, and updates every record's block locators and digests.
void rewrite_vectors(const fs::path& staging,
                     const std::vector<FixtureRow>& rows,
                     const std::map<std::string, VectorOverride>& overrides) {
  const auto index_path = staging / svp::package::kEmbeddingIndexPath;
  auto records = read_jsonl(index_path);
  std::vector<std::byte> stream;
  for (auto& record : records) {
    const auto id = record.at("id").get<std::string>();
    const auto fixture = std::find_if(rows.begin(), rows.end(),
                                      [&](const FixtureRow& row) { return row.row.id == id; });
    require(fixture != rows.end(), "fixture row " + id);
    VectorOverride vector{fixture->vector, static_cast<std::uint32_t>(fixture->vector.size())};
    if (const auto found = overrides.find(id); found != overrides.end()) {
      vector = found->second;
    }
    svp::blocks::BlockWriteSpec spec;
    spec.block_type = svp::blocks::BlockType::embedding;
    spec.extent_0 = 1;
    spec.extent_1 = vector.dimension;
    spec.extent_2 = 1;
    spec.dtype = svp::blocks::DType::float32;
    spec.start_frame = std::numeric_limits<std::uint64_t>::max();
    spec.frame_count = 0;
    if (record.contains("end_us") && record.at("end_us") > record.at("start_us")) {
      spec.start_us = record.at("start_us").get<std::int64_t>();
      spec.end_us = record.at("end_us").get<std::int64_t>();
    }
    const auto block =
        svp::blocks::write_block(stream, spec, reinterpret_cast<const std::byte*>(vector.values.data()),
                                 vector.values.size() * sizeof(float));
    record["block_offset"] = block.block_offset;
    record["block_length"] = block.block_length;
    record["payload_offset"] = block.payload_offset;
    record["uncompressed_size"] = block.uncompressed_size;
    record["compressed_size"] = block.compressed_size;
    record["payload_blake3"] = lower_hex(block.payload_blake3);
    record["block_blake3"] = lower_hex(block.header_blake3);
  }
  write_text(staging / svp::package::kEmbeddingBlocksPath,
             std::string(reinterpret_cast<const char*>(stream.data()), stream.size()));
  write_jsonl(index_path, records);
}

}  // namespace

void break_block(const fs::path& blocks_path, std::uint64_t block_offset) {
  // Where the header keeps compressed_size (RC2 §14.5), and a size no stream has.
  constexpr std::uint64_t kCompressedSizeField = 20;
  constexpr std::array<char, 8> kSize{'\xff', '\xff', '\xff', '\xff',
                                      '\xff', '\xff', '\xff', '\x7f'};
  std::fstream stream(blocks_path, std::ios::binary | std::ios::in | std::ios::out);
  stream.seekp(static_cast<std::streamoff>(block_offset + kCompressedSizeField));
  stream.write(kSize.data(), kSize.size());
  require(stream.good(), "break a staged block");
}

void require(bool condition, const std::string& what) {
  if (!condition) {
    throw std::runtime_error("requirement failed: " + what);
  }
}

const svp::package::EmbeddingSetDescriptor& text_set() {
  static const auto set = set_of("embedset_text", "text", kTextModelId, kTextSearchContract);
  return set;
}

const svp::package::EmbeddingSetDescriptor& vision_set() {
  static const auto set =
      set_of("embedset_vision", "vision", kVisionModelId, kFrameStretchContract);
  return set;
}

const svp::package::EmbeddingSetDescriptor& crop_set() {
  static const auto set =
      set_of("embedset_vision_crop", "vision", kVisionModelId, kCropFitContract);
  return set;
}

std::vector<float> unit_vector(std::uint32_t dimension, std::uint32_t seed) {
  std::mt19937 generator(seed);
  std::uniform_real_distribution<float> component(-1.0F, 1.0F);
  std::vector<float> vector(dimension);
  double norm_squared = 0.0;
  for (float& value : vector) {
    value = component(generator);
    norm_squared += static_cast<double>(value) * value;
  }
  const auto inverse = static_cast<float>(1.0 / std::sqrt(norm_squared));
  for (float& value : vector) {
    value *= inverse;
  }
  return vector;
}

FixtureRow text_observation_row() {
  FixtureRow fixture;
  fixture.row.id = svp::package::embedding_record_id(EmbeddingInputKind::text_observation,
                                                     kTextObservationId);
  fixture.row.set_id = text_set().id;
  fixture.row.input_kind = EmbeddingInputKind::text_observation;
  fixture.row.input_ref = std::string{kTextRegionId};
  fixture.row.time =
      svp::package::EmbeddingInterval{.start_us = kTextRegionStartUs, .end_us = kTextRegionEndUs};
  fixture.vector = unit_vector(text_set().dimension, 1);
  return fixture;
}

FixtureRow shot_keyframe_row() {
  FixtureRow fixture;
  fixture.row.id =
      svp::package::embedding_record_id(EmbeddingInputKind::shot_keyframe, kShotId);
  fixture.row.set_id = vision_set().id;
  fixture.row.input_kind = EmbeddingInputKind::shot_keyframe;
  fixture.row.input_ref = std::string{kShotId};
  fixture.row.time = svp::package::EmbeddingSample{.sample_time_us = kFramePtsUs,
                                                   .source_frame_ref = std::string{kFrameId}};
  fixture.vector = unit_vector(vision_set().dimension, 2);
  return fixture;
}

std::vector<FixtureRow> complete_rows() {
  return {text_observation_row(), shot_keyframe_row()};
}

std::vector<nlohmann::json> model_hash_records() {
  // The crop set shares the vision set's bundle and so its model record.
  std::vector<nlohmann::json> records;
  for (const auto* set : {&text_set(), &vision_set()}) {
    records.push_back({{"id", set->model_id},
                       {"model_bundle_id", set->model_bundle_id},
                       {"bundle_blake3", "blake3:" + set->model_blake3}});
  }
  return records;
}

nlohmann::json coverage_record(const std::map<std::string, std::string>& omitted_category_switches) {
  nlohmann::json categories = nlohmann::json::object();
  for (const auto* key : {"transcript_chunk", "visible_text", "shot_keyframe", "scene_text",
                          "scene_visual", "entity_primary_crop", "speaker_voice"}) {
    categories[key] = {{"state", "enabled"}};
  }
  for (const auto& [category, switch_name] : omitted_category_switches) {
    categories[category] = {{"state", "omitted_by_request"}, {"switch", switch_name}};
  }
  return {{"schema_version", "svp-embedding-coverage-1"}, {"categories", categories}};
}

std::vector<nlohmann::json> read_jsonl(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::vector<nlohmann::json> records;
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty()) {
      records.push_back(nlohmann::json::parse(line));
    }
  }
  return records;
}

void write_jsonl(const fs::path& path, const std::vector<nlohmann::json>& records) {
  std::string text;
  for (const auto& record : records) {
    text += record.dump() + "\n";
  }
  write_text(path, text);
}

void write_completed_empty_transcript(const fs::path& staging) {
  write_text(staging / svp::package::kTranscriptMetadataPath,
             nlohmann::json{{"language",
                             {{"primary", "zxx"},
                              {"detected", nlohmann::json::array()},
                              {"mode", "none"},
                              {"confidence", 0.0}}},
                            {"word_count", 0},
                            {"speaker_count", 0},
                            {"asr_status", svp::package::kTranscriptCompletedAsrStatus}}
                 .dump());
  write_jsonl(staging / svp::package::kTranscriptWordsPath, {});
  write_jsonl(staging / "transcript" / "speech_regions.jsonl", {});
}

void write_test_index(const fs::path& staging) {
  require(svp::package::write_index_foundation(staging, kManifest), "index written");
}

void write_test_package(const fs::path& package, const fs::path& staging) {
  require(svp::package::write_package_skeleton(package, staging, "", kManifest),
          "package written");
}

ValidationReport validate_test_package(const fs::path& package) {
  const fs::path source_root{SVP_SOURCE_DIR};
  ValidatorOptions options;
  options.validation_codes_path = source_root / "spec" / "registries" / "validation-codes.json";
  options.registry_root_path = source_root / "spec" / "registries";
  options.schema_root_path = source_root / "spec" / "schemas";
  return validate_package(package, options);
}

BuiltPackage::BuiltPackage(const std::string& name, const PackageSpec& spec)
    : root_(fs::temp_directory_path() /
            ("svp-embedding-" + name + "-" + std::to_string(std::random_device{}()))) {
  fs::remove_all(root_);
  const auto staging = root_ / "staging";
  fs::create_directories(staging);
  write_source_layers(staging);
  if (spec.coverage.has_value()) {
    write_text(staging / "provenance" / "embedding_coverage.json", spec.coverage->dump(2));
  }
  commit_embeddings(staging, spec.sets, spec.rows);
  if (spec.edit_staging) {
    spec.edit_staging(staging);
  }
  write_test_index(staging);
  if (spec.edit_index) {
    edit_index(staging, spec.edit_index);
  }
  if (!spec.vector_overrides.empty()) {
    rewrite_vectors(staging, spec.rows, spec.vector_overrides);
  }
  if (spec.edit_after_index) {
    spec.edit_after_index(staging);
  }
  package_ = root_ / "test.svp";
  write_test_package(package_, staging);
}

BuiltPackage::~BuiltPackage() {
  std::error_code ignored;
  fs::remove_all(root_, ignored);
}

ValidationReport BuiltPackage::validate() const { return validate_test_package(package_); }

ValidationReport build_and_validate(const std::string& name, const PackageSpec& spec) {
  return BuiltPackage{name, spec}.validate();
}

std::vector<ValidationFinding> embedding_findings(const ValidationReport& report) {
  std::vector<ValidationFinding> findings;
  for (const auto* bucket : {&report.errors, &report.warnings, &report.infos}) {
    for (const auto& finding : *bucket) {
      if (std::find(kEmbeddingCodes.begin(), kEmbeddingCodes.end(), finding.code) !=
          kEmbeddingCodes.end()) {
        findings.push_back(finding);
      }
    }
  }
  return findings;
}

bool has_finding(const std::vector<ValidationFinding>& findings,
                 std::string_view code,
                 std::string_view path) {
  return std::any_of(findings.begin(), findings.end(), [&](const ValidationFinding& finding) {
    return finding.code == code && finding.path == path;
  });
}

bool has_code(const std::vector<ValidationFinding>& findings, std::string_view code) {
  return std::any_of(findings.begin(), findings.end(),
                     [&](const ValidationFinding& finding) { return finding.code == code; });
}

}  // namespace svp::validation::test
