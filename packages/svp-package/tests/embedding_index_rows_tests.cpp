// The searchable embedding rows of the staging index (RC2 §16.2.5 item 9,
// §17.2, §17.3, §17.5, §17.6), written through write_index_foundation from
// output the embedding block writer committed.

#include "svp/package/binary_blocks_manifest.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/embedding_record_id.hpp"
#include "svp/package/index_logical_rows.hpp"
#include "svp/package/index_writer.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/package/vector_index_table.hpp"
#include "svp/blocks/block_writer.hpp"

#include <blake3.h>
#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

namespace fs = std::filesystem;
using svp::package::EmbeddingBlockWriter;
using svp::package::EmbeddingInputKind;
using svp::package::EmbeddingInterval;
using svp::package::EmbeddingRow;
using svp::package::EmbeddingSample;
using svp::package::EmbeddingSetDescriptor;
using svp::package::embedding_record_id;

namespace {

void require(bool condition, const std::string& message) {
  if (!condition) {
    throw std::runtime_error(message);
  }
}

class TemporaryDirectory {
 public:
  explicit TemporaryDirectory(const std::string& name)
      : path(fs::temp_directory_path() / (name + "-" + std::to_string(std::random_device{}()))) {
    fs::remove_all(path);
    fs::create_directories(path);
  }
  ~TemporaryDirectory() {
    std::error_code error;
    fs::remove_all(path, error);
  }
  fs::path path;
};

std::string read_text(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream text;
  text << in.rdbuf();
  return text.str();
}

void write_text(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << text;
}

std::vector<nlohmann::json> read_jsonl(const fs::path& path) {
  std::vector<nlohmann::json> records;
  std::istringstream lines(read_text(path));
  std::string line;
  while (std::getline(lines, line)) {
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

std::string blake3_reference(const std::string& bytes) {
  blake3_hasher hasher;
  blake3_hasher_init(&hasher);
  blake3_hasher_update(&hasher, bytes.data(), bytes.size());
  std::array<std::uint8_t, BLAKE3_OUT_LEN> digest{};
  blake3_hasher_finalize(&hasher, digest.data(), digest.size());
  std::string text = "blake3:";
  for (const std::uint8_t byte : digest) {
    text += "0123456789abcdef"[byte >> 4U];
    text += "0123456789abcdef"[byte & 0x0FU];
  }
  return text;
}

// A unit vector of `dimension` floats from a fixed seed.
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

EmbeddingSetDescriptor set_of(const std::string& id, const std::string& modality,
                              std::uint32_t dimension) {
  return {.id = id,
          .modality = modality,
          .model_id = "model_" + id,
          .model_bundle_id = "model_" + id + "@bundle",
          .model_blake3 = std::string(64, 'a'),
          .model_file_blake3 = std::string(64, 'b'),
          .preprocessing_id = "preprocess_" + id + "_v1",
          .dimension = dimension};
}

const EmbeddingSetDescriptor kTextSet = set_of("embedset_text", "text", 768);
const EmbeddingSetDescriptor kVisionSet = set_of("embedset_vision", "vision", 768);
const EmbeddingSetDescriptor kCropSet = set_of("embedset_vision_crop", "vision", 768);
// A set of another dimension than the vector table's.
const EmbeddingSetDescriptor kVoiceSet = set_of("embedset_voice", "voice", 512);

constexpr std::string_view kChunkId = "chunk_000001_000002";

struct TestRow {
  EmbeddingRow row;
  std::vector<float> vector;
};

TestRow interval_row(EmbeddingInputKind kind, const std::string& input_ref,
                     const EmbeddingSetDescriptor& set, std::int64_t start_us,
                     std::int64_t end_us, std::uint32_t seed, std::string id = {}) {
  TestRow test;
  test.row.id = id.empty() ? embedding_record_id(kind, input_ref) : std::move(id);
  test.row.set_id = set.id;
  test.row.input_kind = kind;
  test.row.input_ref = input_ref;
  test.row.time = EmbeddingInterval{.start_us = start_us, .end_us = end_us};
  test.vector = unit_vector(set.dimension, seed);
  return test;
}

TestRow point_row(EmbeddingInputKind kind, const std::string& input_ref,
                  const EmbeddingSetDescriptor& set, std::int64_t sample_time_us,
                  const std::string& frame_ref, std::uint32_t seed) {
  TestRow test;
  test.row.id = embedding_record_id(kind, input_ref);
  test.row.set_id = set.id;
  test.row.input_kind = kind;
  test.row.input_ref = input_ref;
  test.row.time = EmbeddingSample{.sample_time_us = sample_time_us, .source_frame_ref = frame_ref};
  test.vector = unit_vector(set.dimension, seed);
  return test;
}

// One row of every input kind: interval kinds (one on a single instant),
// point kinds, two vision sets and a voice set of another dimension.
std::vector<TestRow> rows_of_every_kind() {
  return {
      interval_row(EmbeddingInputKind::transcript_chunk, std::string(kChunkId), kTextSet, 0,
                   1'000'000, 1),
      interval_row(EmbeddingInputKind::text_observation, "text_region_000001", kTextSet,
                   1'000'000, 1'000'000, 2, "embed_text_obs_000001"),
      interval_row(EmbeddingInputKind::text_observation, "text_region_000002", kTextSet,
                   1'200'000, 1'800'000, 3, "embed_text_obs_000002"),
      point_row(EmbeddingInputKind::shot_keyframe, "shot_000001", kVisionSet, 250'000,
                "frame_000006", 4),
      interval_row(EmbeddingInputKind::scene_transcript_window, "scene_000001", kTextSet, 0,
                   2'000'000, 5),
      interval_row(EmbeddingInputKind::scene_visual, "scene_000001", kVisionSet, 0, 2'000'000, 6),
      point_row(EmbeddingInputKind::entity_primary_crop, "entity_000001", kCropSet, 750'000,
                "frame_000018", 7),
      interval_row(EmbeddingInputKind::speaker_voice, "speaker_0001", kVoiceSet, 0, 900'000, 8),
      interval_row(EmbeddingInputKind::speaker_voice_observation, "voiceobs_w000000_0001",
                   kVoiceSet, 100'000, 600'000, 9),
  };
}

nlohmann::json chunk_record() {
  return {{"id", kChunkId},
          {"first_word_id", "word_000001"},
          {"last_word_id", "word_000002"},
          {"word_count", 2},
          {"start_us", 0},
          {"end_us", 1'000'000},
          {"start_sec", "0.000"},
          {"end_sec", "1.000"},
          {"chunk_policy_id", "transcript_word_window_v1"},
          {"embedding_ref", "embed_chunk_000001_000002"}};
}

const nlohmann::json kPackageManifest = {{"package_id", "svp_index_rows_test"},
                                         {"created_utc", "2026-06-20T00:00:00Z"}};

// Commits `rows`, added in the given order, and the chunk record, then writes
// the index. Returns whether the index write succeeded.
void stage_embeddings(const fs::path& staging, const std::vector<TestRow>& rows) {
  EmbeddingBlockWriter writer(staging);
  for (const auto& set : {kTextSet, kVisionSet, kCropSet, kVoiceSet}) {
    writer.declare_set(set);
  }
  for (const TestRow& test : rows) {
    writer.add(test.row, test.vector);
  }
  (void)writer.commit();
  write_jsonl(staging / svp::package::kTranscriptChunksPath, {chunk_record()});
}

struct DatabaseDeleter {
  void operator()(sqlite3* database) const noexcept { sqlite3_close(database); }
};
using Database = std::unique_ptr<sqlite3, DatabaseDeleter>;

// Opens the staged index read-only with extension loading disabled and the
// vector module registered, as a reader does (RC2 §17.5 step 1).
Database open_index(const fs::path& staging) {
  sqlite3* raw = nullptr;
  const auto path = staging / "index" / "index.sqlite";
  require(sqlite3_open_v2(path.string().c_str(), &raw, SQLITE_OPEN_READONLY, nullptr) == SQLITE_OK,
          "open staged index");
  Database database{raw};
  sqlite3_db_config(database.get(), SQLITE_DBCONFIG_ENABLE_LOAD_EXTENSION, 0, nullptr);
  svp::package::register_vector_index_module(*database);
  return database;
}

using SqlValue = std::variant<std::monostate, std::int64_t, double, std::string>;
using SqlRow = std::vector<SqlValue>;

std::vector<SqlRow> query(sqlite3& database, const std::string& sql,
                          const std::function<void(sqlite3_stmt*)>& bind = {}) {
  sqlite3_stmt* statement = nullptr;
  require(sqlite3_prepare_v2(&database, sql.c_str(), -1, &statement, nullptr) == SQLITE_OK,
          "prepare " + sql + ": " + sqlite3_errmsg(&database));
  if (bind) {
    bind(statement);
  }
  std::vector<SqlRow> rows;
  int status = SQLITE_ROW;
  while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
    SqlRow row;
    for (int column = 0; column < sqlite3_column_count(statement); ++column) {
      switch (sqlite3_column_type(statement, column)) {
        case SQLITE_INTEGER:
          row.emplace_back(static_cast<std::int64_t>(sqlite3_column_int64(statement, column)));
          break;
        case SQLITE_FLOAT:
          row.emplace_back(sqlite3_column_double(statement, column));
          break;
        case SQLITE_NULL:
          row.emplace_back(std::monostate{});
          break;
        default: {
          const auto* bytes = static_cast<const char*>(sqlite3_column_blob(statement, column));
          row.emplace_back(std::string(bytes == nullptr ? "" : bytes,
                                       static_cast<std::size_t>(sqlite3_column_bytes(statement, column))));
        }
      }
    }
    rows.push_back(std::move(row));
  }
  const bool done = status == SQLITE_DONE;
  sqlite3_finalize(statement);
  require(done, "step " + sql);
  return rows;
}

std::string text_of(const SqlValue& value) { return std::get<std::string>(value); }
std::int64_t int_of(const SqlValue& value) { return std::get<std::int64_t>(value); }
bool is_null(const SqlValue& value) { return std::holds_alternative<std::monostate>(value); }

std::string vector_bytes(const std::vector<float>& vector) {
  std::string bytes(vector.size() * sizeof(float), '\0');
  std::memcpy(bytes.data(), vector.data(), bytes.size());
  return bytes;
}

nlohmann::json read_index_manifest(const fs::path& staging) {
  return nlohmann::json::parse(read_text(staging / "index" / "index_manifest.json"));
}

struct ExpectedTime {
  std::int64_t start_us;
  std::int64_t end_us;
};

// RC2 §17.2 item 1, derived from the committed record.
ExpectedTime index_time_of(const nlohmann::json& record) {
  const auto kind = svp::package::parse_embedding_input_kind(record.at("input_kind").get<std::string>());
  require(kind.has_value(), "known input kind");
  if (svp::package::embedding_input_kind_is_point(*kind)) {
    const auto sample = record.at("sample_time_us").get<std::int64_t>();
    return {sample, sample};
  }
  return {record.at("start_us").get<std::int64_t>(), record.at("end_us").get<std::int64_t>()};
}

std::uint32_t dimension_of(const nlohmann::json& record) {
  return record.at("dimension").get<std::uint32_t>();
}

void test_rows_for_every_input_kind() {
  TemporaryDirectory staging("svp-index-rows-kinds");
  const std::vector<TestRow> rows = rows_of_every_kind();
  stage_embeddings(staging.path, rows);
  require(svp::package::write_index_foundation(staging.path, kPackageManifest), "index written");

  std::map<std::string, std::vector<float>> vectors;
  for (const TestRow& test : rows) {
    vectors.emplace(test.row.id, test.vector);
  }
  const auto records = read_jsonl(staging.path / svp::package::kEmbeddingIndexPath);
  require(records.size() == rows.size(), "every row committed");
  std::set<std::string> kinds;
  for (const auto& record : records) {
    kinds.insert(record.at("input_kind").get<std::string>());
  }
  require(kinds.size() == 8, "every input kind is covered");

  auto database = open_index(staging.path);

  // Transcript chunk locator rows.
  const auto chunk_objects = query(*database,
                                   "SELECT object_type, start_us, end_us, json_path FROM objects "
                                   "WHERE object_id = '" + std::string(kChunkId) + "'");
  require(chunk_objects.size() == 1, "one chunk object row");
  require(text_of(chunk_objects[0][0]) == "transcript_chunk", "chunk object type");
  require(int_of(chunk_objects[0][1]) == chunk_record().at("start_us").get<std::int64_t>() &&
              int_of(chunk_objects[0][2]) == chunk_record().at("end_us").get<std::int64_t>(),
          "chunk object time");
  require(text_of(chunk_objects[0][3]) == svp::package::kTranscriptChunksPath, "chunk json path");
  require(query(*database, "SELECT 1 FROM temporal_spans WHERE object_id = '" +
                               std::string(kChunkId) + "' AND object_type = 'transcript_chunk'")
                  .size() == 1,
          "one chunk span row");

  std::size_t expected_rowid = 0;
  for (const auto& record : records) {
    const std::string id = record.at("id").get<std::string>();
    const ExpectedTime time = index_time_of(record);

    const auto objects = query(*database,
                               "SELECT object_type, start_us, end_us, json_path FROM objects "
                               "WHERE object_id = '" + id + "'");
    require(objects.size() == 1, id + " has one object row");
    require(text_of(objects[0][0]) == "embedding" &&
                int_of(objects[0][1]) == time.start_us && int_of(objects[0][2]) == time.end_us &&
                text_of(objects[0][3]) == svp::package::kEmbeddingIndexPath,
            id + " object row");

    const auto spans = query(*database,
                             "SELECT object_type, start_us, end_us FROM temporal_spans "
                             "WHERE object_id = '" + id + "'");
    require(spans.size() == 1 && text_of(spans[0][0]) == "embedding" &&
                int_of(spans[0][1]) == time.start_us && int_of(spans[0][2]) == time.end_us,
            id + " span row");

    const auto blocks = query(*database,
                              "SELECT block_type, block_file, block_offset, block_length, "
                              "payload_offset, uncompressed_size, compressed_size, extent_0, "
                              "extent_1, extent_2, dtype, start_frame, frame_count, start_us, "
                              "end_us, payload_blake3, header_blake3, block_blake3 "
                              "FROM binary_blocks WHERE block_id = '" + id + "'");
    require(blocks.size() == 1, id + " has one block row");
    const SqlRow& block = blocks[0];
    require(text_of(block[0]) == "embedding", id + " block type");
    require(text_of(block[1]) == record.at("block_file").get<std::string>(), id + " block file");
    require(int_of(block[2]) == record.at("block_offset").get<std::int64_t>() &&
                int_of(block[3]) == record.at("block_length").get<std::int64_t>() &&
                int_of(block[4]) == record.at("payload_offset").get<std::int64_t>() &&
                int_of(block[5]) == record.at("uncompressed_size").get<std::int64_t>() &&
                int_of(block[6]) == record.at("compressed_size").get<std::int64_t>(),
            id + " block locators");
    require(int_of(block[7]) == 1 && int_of(block[8]) == dimension_of(record) &&
                int_of(block[9]) == 1 && int_of(block[10]) == 4,
            id + " block extents and dtype");
    require(is_null(block[11]) && is_null(block[12]), id + " non-frame block");
    require(int_of(block[13]) == time.start_us && int_of(block[14]) == time.end_us,
            id + " block times are the record's index times");
    require(text_of(block[15]) == record.at("payload_blake3").get<std::string>() &&
                text_of(block[16]) == record.at("block_blake3").get<std::string>() &&
                text_of(block[17]) == record.at("block_blake3").get<std::string>(),
            id + " block digests");

    const auto vector_rows = query(*database,
                                   "SELECT rowid, embedding, object_type, start_us, end_us "
                                   "FROM vector_index WHERE object_id = '" +
                                       record.at("input_ref").get<std::string>() +
                                       "' AND embedding_set_id = '" +
                                       record.at("embedding_set_id").get<std::string>() + "'");
    if (dimension_of(record) != svp::package::kVectorIndexDimension) {
      require(vector_rows.empty(), id + " of another dimension has no vector row");
      continue;
    }
    ++expected_rowid;
    require(vector_rows.size() == 1, id + " has one vector row");
    const SqlRow& vector = vector_rows[0];
    require(int_of(vector[0]) == static_cast<std::int64_t>(expected_rowid),
            id + " rowid is its position among declared-dimension records");
    require(text_of(vector[1]) == vector_bytes(vectors.at(id)), id + " vector round-trips");
    require(text_of(vector[2]) == record.at("input_kind").get<std::string>(), id + " object type");
    require(int_of(vector[3]) == time.start_us && int_of(vector[4]) == time.end_us,
            id + " vector times");
  }
  require(query(*database, "SELECT 1 FROM vector_index").size() == expected_rowid,
          "vector rows only for declared-dimension records");
  require(query(*database, "SELECT 1 FROM objects").size() == records.size() + 1,
          "object rows for every record and chunk");
  std::cout << "test_rows_for_every_input_kind: passed\n";
}

void test_point_and_interval_times() {
  TemporaryDirectory staging("svp-index-rows-times");
  stage_embeddings(staging.path, rows_of_every_kind());
  require(svp::package::write_index_foundation(staging.path, kPackageManifest), "index written");
  auto database = open_index(staging.path);

  // A point kind uses its sample time in both columns everywhere.
  const std::string shot = embedding_record_id(EmbeddingInputKind::shot_keyframe, "shot_000001");
  for (const std::string& sql :
       {"SELECT start_us, end_us FROM objects WHERE object_id = '" + shot + "'",
        "SELECT start_us, end_us FROM temporal_spans WHERE object_id = '" + shot + "'",
        "SELECT start_us, end_us FROM binary_blocks WHERE block_id = '" + shot + "'",
        std::string("SELECT start_us, end_us FROM vector_index WHERE object_id = 'shot_000001'")}) {
    const auto rows = query(*database, sql);
    require(rows.size() == 1 && int_of(rows[0][0]) == 250'000 && int_of(rows[0][1]) == 250'000,
            "point kind time: " + sql);
  }
  // An interval row on one instant keeps its times, although its block
  // header carries the absent-time sentinel.
  const auto single = query(*database,
                            "SELECT start_us, end_us FROM binary_blocks "
                            "WHERE block_id = 'embed_text_obs_000001'");
  require(single.size() == 1 && int_of(single[0][0]) == 1'000'000 &&
              int_of(single[0][1]) == 1'000'000,
          "single-instant interval keeps its time");
  const auto interval = query(*database,
                              "SELECT start_us, end_us FROM vector_index "
                              "WHERE object_id = 'scene_000001' AND object_type = 'scene_visual'");
  require(interval.size() == 1 && int_of(interval[0][0]) == 0 &&
              int_of(interval[0][1]) == 2'000'000,
          "interval kind time");
  std::cout << "test_point_and_interval_times: passed\n";
}

using VectorKey = std::tuple<std::int64_t, std::string, std::string, std::string>;

std::vector<VectorKey> vector_keys(const fs::path& staging) {
  auto database = open_index(staging);
  std::vector<VectorKey> keys;
  for (const auto& row : query(*database,
                               "SELECT rowid, object_type, object_id, embedding_set_id "
                               "FROM vector_index ORDER BY rowid")) {
    keys.emplace_back(int_of(row[0]), text_of(row[1]), text_of(row[2]), text_of(row[3]));
  }
  return keys;
}

void test_rowids_do_not_depend_on_append_order() {
  const std::vector<TestRow> rows = rows_of_every_kind();
  std::vector<TestRow> reversed(rows.rbegin(), rows.rend());
  std::vector<TestRow> interleaved;
  for (std::size_t index = 0; index < rows.size(); index += 2) {
    interleaved.push_back(rows[index]);
  }
  for (std::size_t index = 1; index < rows.size(); index += 2) {
    interleaved.push_back(rows[index]);
  }

  TemporaryDirectory first("svp-index-rows-order-a");
  stage_embeddings(first.path, rows);
  require(svp::package::write_index_foundation(first.path, kPackageManifest), "first index");
  const auto expected_keys = vector_keys(first.path);
  const auto expected_manifest = read_index_manifest(first.path);
  require(!expected_keys.empty(), "vector rows written");
  for (std::size_t index = 0; index < expected_keys.size(); ++index) {
    require(std::get<0>(expected_keys[index]) == static_cast<std::int64_t>(index + 1),
            "rowids are 1-based and dense");
  }

  for (const auto* order : {&reversed, &interleaved}) {
    TemporaryDirectory other("svp-index-rows-order-b");
    stage_embeddings(other.path, *order);
    require(svp::package::write_index_foundation(other.path, kPackageManifest), "other index");
    require(vector_keys(other.path) == expected_keys, "same rowid for every vector row");
    const auto manifest = read_index_manifest(other.path);
    require(manifest.at("logical_rows_blake3") == expected_manifest.at("logical_rows_blake3"),
            "same logical row stream");
    require(manifest.at("created_from").at("binary_blocks_manifest_blake3") ==
                expected_manifest.at("created_from").at("binary_blocks_manifest_blake3"),
            "same block manifest digest");
  }
  std::cout << "test_rowids_do_not_depend_on_append_order: passed\n";
}

nlohmann::json block_record(const std::string& id, const std::string& file, std::uint64_t offset,
                            char digest_fill) {
  return {{"id", id},
          {"frame_id", "frame_000001"},
          {"block_file", file},
          {"block_offset", offset},
          {"block_length", 170},
          {"payload_offset", offset + 160},
          {"uncompressed_size", 64},
          {"compressed_size", 10},
          {"payload_blake3", std::string(64, digest_fill)},
          {"block_blake3", std::string(64, static_cast<char>(digest_fill + 1))}};
}

void test_canonical_block_manifest_bytes() {
  const std::string depth = "spatial/depth.blocks.svpdz";
  const std::string mask = "spatial/masks.blocks.svpmz";
  const std::vector<nlohmann::json> records = {
      block_record("mask_000001", mask, 0, '1'),
      block_record("depth_000002", depth, 1000, '3'),
      block_record("depth_000001", depth, 200, '5'),
      // A second record of the same block contributes no second entry.
      block_record("depth_000001_again", depth, 200, '5'),
  };
  auto line = [](const std::string& file, std::uint64_t offset, char fill) {
    return "{\"block_blake3\":\"" + std::string(64, static_cast<char>(fill + 1)) +
           "\",\"block_file\":\"" + file + "\",\"block_length\":170,\"block_offset\":" +
           std::to_string(offset) + ",\"compressed_size\":10,\"payload_blake3\":\"" +
           std::string(64, fill) + "\",\"payload_offset\":" + std::to_string(offset + 160) +
           ",\"uncompressed_size\":64}\n";
  };
  const std::string expected = line(depth, 200, '5') + line(depth, 1000, '3') + line(mask, 0, '1');
  require(svp::package::canonical_binary_blocks_manifest(records) == expected,
          "canonical block manifest bytes");
  require(svp::package::canonical_binary_blocks_manifest({}).empty(), "no blocks, no bytes");

  auto rejects = [](std::vector<nlohmann::json> bad) {
    try {
      (void)svp::package::canonical_binary_blocks_manifest(bad);
    } catch (const std::invalid_argument&) {
      return true;
    }
    return false;
  };
  auto disagreeing = block_record("depth_000001_again", depth, 200, '5');
  disagreeing["compressed_size"] = 11;
  require(rejects({block_record("depth_000001", depth, 200, '5'), disagreeing}),
          "records of one block must agree");
  auto prefixed = block_record("depth_000001", depth, 200, '5');
  prefixed["payload_blake3"] = "blake3:" + std::string(64, '5');
  require(rejects({prefixed}), "digests are bare hexadecimal");
  auto missing = block_record("depth_000001", depth, 200, '5');
  missing.erase("payload_offset");
  require(rejects({missing}), "every manifest key is required");
  std::cout << "test_canonical_block_manifest_bytes: passed\n";
}

std::string hex_digest(const std::array<std::uint8_t, 32>& digest) {
  std::string text;
  for (const std::uint8_t byte : digest) {
    text += "0123456789abcdef"[byte >> 4U];
    text += "0123456789abcdef"[byte & 0x0FU];
  }
  return text;
}

struct SpatialRecords {
  std::vector<nlohmann::json> depth;
  std::vector<nlohmann::json> masks;
};

nlohmann::json spatial_record(const std::string& id, const std::string& block_file,
                              const svp::blocks::WrittenBlockInfo& block) {
  return {{"id", id},
          {"frame_id", "frame_000001"},
          {"block_file", block_file},
          {"block_offset", block.block_offset},
          {"block_length", block.block_length},
          {"payload_offset", block.payload_offset},
          {"uncompressed_size", block.uncompressed_size},
          {"compressed_size", block.compressed_size},
          {"payload_blake3", hex_digest(block.payload_blake3)},
          {"block_blake3", hex_digest(block.header_blake3)}};
}

// Commits a depth stream of two frame blocks and a mask stream with one block
// referenced by two records, and their index records.
SpatialRecords stage_spatial_blocks(const fs::path& staging) {
  SpatialRecords records;
  const std::string depth_file = "spatial/depth.blocks.svpdz";
  const std::string mask_file = "spatial/masks.blocks.svpmz";

  std::vector<std::byte> depth_stream;
  for (std::uint64_t frame = 0; frame < 2; ++frame) {
    svp::blocks::BlockWriteSpec spec;
    spec.block_type = svp::blocks::BlockType::depth;
    spec.extent_0 = 4;
    spec.extent_1 = 2;
    spec.extent_2 = 1;
    spec.dtype = svp::blocks::DType::uint16;
    spec.start_frame = frame;
    spec.frame_count = 1;
    std::vector<std::uint16_t> depth(spec.extent_0 * spec.extent_1,
                                     static_cast<std::uint16_t>(frame * 1000 + 7));
    const auto block = svp::blocks::write_block(
        depth_stream, spec, reinterpret_cast<const std::byte*>(depth.data()),
        depth.size() * sizeof(std::uint16_t));
    records.depth.push_back(
        spatial_record("depth_frame_00000" + std::to_string(frame + 1), depth_file, block));
  }

  std::vector<std::byte> mask_stream;
  svp::blocks::BlockWriteSpec spec;
  spec.block_type = svp::blocks::BlockType::mask;
  spec.extent_0 = 8;
  spec.extent_1 = 2;
  spec.extent_2 = 1;
  spec.dtype = svp::blocks::DType::bitpacked_lsb_first;
  spec.start_frame = 0;
  spec.frame_count = 1;
  const std::array<std::uint8_t, 2> bits{0x0F, 0xF0};
  const auto mask = svp::blocks::write_block(
      mask_stream, spec, reinterpret_cast<const std::byte*>(bits.data()), bits.size());
  records.masks.push_back(spatial_record("mask_000002", mask_file, mask));
  records.masks.push_back(spatial_record("mask_000001", mask_file, mask));

  write_text(staging / depth_file,
             std::string(reinterpret_cast<const char*>(depth_stream.data()), depth_stream.size()));
  write_text(staging / mask_file,
             std::string(reinterpret_cast<const char*>(mask_stream.data()), mask_stream.size()));
  write_jsonl(staging / svp::package::kDepthIndexRecordPath, records.depth);
  write_jsonl(staging / svp::package::kMaskIndexRecordPath, records.masks);
  return records;
}

std::vector<nlohmann::json> all_block_records(const fs::path& staging) {
  std::vector<nlohmann::json> records;
  for (const std::string_view path : svp::package::kBlockIndexRecordPaths) {
    for (auto& record : read_jsonl(staging / path)) {
      records.push_back(std::move(record));
    }
  }
  return records;
}

void test_binary_blocks_match_the_block_manifest() {
  TemporaryDirectory staging("svp-index-rows-block-set");
  stage_embeddings(staging.path, rows_of_every_kind());
  stage_spatial_blocks(staging.path);
  require(svp::package::write_index_foundation(staging.path, kPackageManifest), "index written");

  // The canonical manifest's entries, keyed by (block_file, block_offset).
  std::map<std::pair<std::string, std::int64_t>, nlohmann::json> manifest_blocks;
  std::istringstream lines(
      svp::package::canonical_binary_blocks_manifest(all_block_records(staging.path)));
  std::string line;
  while (std::getline(lines, line)) {
    const auto entry = nlohmann::json::parse(line);
    manifest_blocks.emplace(std::pair{entry.at("block_file").get<std::string>(),
                                      entry.at("block_offset").get<std::int64_t>()},
                            entry);
  }

  auto database = open_index(staging.path);
  const auto rows = query(*database,
                          "SELECT block_file, block_offset, block_length, payload_offset, "
                          "uncompressed_size, compressed_size, payload_blake3, block_blake3, "
                          "block_id, block_type, start_frame, frame_count, start_us, end_us "
                          "FROM binary_blocks");
  std::set<std::pair<std::string, std::int64_t>> table_blocks;
  std::set<std::string> block_types;
  for (const SqlRow& row : rows) {
    const std::pair key{text_of(row[0]), int_of(row[1])};
    require(table_blocks.insert(key).second, "one row per block");
    const auto entry = manifest_blocks.find(key);
    require(entry != manifest_blocks.end(), "every binary_blocks row is a manifest block");
    const nlohmann::json& expected = entry->second;
    require(int_of(row[2]) == expected.at("block_length").get<std::int64_t>() &&
                int_of(row[3]) == expected.at("payload_offset").get<std::int64_t>() &&
                int_of(row[4]) == expected.at("uncompressed_size").get<std::int64_t>() &&
                int_of(row[5]) == expected.at("compressed_size").get<std::int64_t>() &&
                text_of(row[6]) == expected.at("payload_blake3").get<std::string>() &&
                text_of(row[7]) == expected.at("block_blake3").get<std::string>(),
            "binary_blocks row agrees with its manifest entry");
    const std::string block_type = text_of(row[9]);
    block_types.insert(block_type);
    if (block_type == "embedding") {
      continue;
    }
    // A frame block keeps its header frame range; its header is not
    // time-bound, so the row has no times.
    require(!is_null(row[10]) && int_of(row[11]) == 1 && is_null(row[12]) && is_null(row[13]),
            "frame block columns");
    if (block_type == "mask") {
      require(text_of(row[8]) == "mask_000001", "a shared block is keyed by its smallest record ID");
    }
  }
  require(table_blocks.size() == manifest_blocks.size(), "every manifest block has a row");
  require(block_types == std::set<std::string>{"depth", "embedding", "mask"},
          "depth, mask and embedding blocks");
  const auto depth_frames = query(*database,
                                  "SELECT start_frame FROM binary_blocks WHERE block_type = 'depth' "
                                  "ORDER BY block_offset");
  require(depth_frames.size() == 2 && int_of(depth_frames[0][0]) == 0 &&
              int_of(depth_frames[1][0]) == 1,
          "depth rows carry their header frame index");
  database.reset();

  // A spatial record that disagrees with its verified header fails the index.
  auto depth = read_jsonl(staging.path / svp::package::kDepthIndexRecordPath);
  depth[1]["payload_blake3"] = std::string(64, '0');
  write_jsonl(staging.path / svp::package::kDepthIndexRecordPath, depth);
  require(!svp::package::write_index_foundation(staging.path, kPackageManifest),
          "a depth record that differs from its header fails the index");
  std::cout << "test_binary_blocks_match_the_block_manifest: passed\n";
}

void test_index_manifest_block_digest() {
  {
    TemporaryDirectory staging("svp-index-rows-digest");
    stage_embeddings(staging.path, rows_of_every_kind());
    stage_spatial_blocks(staging.path);
    require(svp::package::write_index_foundation(staging.path, kPackageManifest), "index written");

    const std::vector<nlohmann::json> all = all_block_records(staging.path);
    const auto manifest = read_index_manifest(staging.path);
    require(manifest.at("created_from").at("binary_blocks_manifest_blake3") ==
                blake3_reference(svp::package::canonical_binary_blocks_manifest(all)),
            "digest of the canonical block manifest");
    require(!fs::exists(staging.path / "binary_blocks_manifest.json"),
            "no block manifest file is written");
  }
  {
    TemporaryDirectory staging("svp-index-rows-empty");
    require(svp::package::write_index_foundation(staging.path, kPackageManifest), "empty index");
    const auto manifest = read_index_manifest(staging.path);
    require(manifest.at("created_from").at("binary_blocks_manifest_blake3") ==
                blake3_reference(""),
            "no blocks hash to the digest of zero bytes");
    auto database = open_index(staging.path);
    require(query(*database, "SELECT 1 FROM vector_index").empty() &&
                query(*database, "SELECT 1 FROM binary_blocks").empty() &&
                query(*database, "SELECT 1 FROM objects").empty(),
            "no embedding rows without embeddings");
  }
  std::cout << "test_index_manifest_block_digest: passed\n";
}

// Captures the vector table's place in the canonical logical row stream.
class VectorTableVisitor final : public svp::package::LogicalRowStreamVisitor {
 public:
  void on_table(const svp::package::LogicalTableDescriptor& table) override {
    if (table.name == svp::package::kVectorIndexTableName) {
      descriptor = table;
    }
  }
  void on_row(const svp::package::LogicalTableDescriptor& table,
              const nlohmann::json& values) override {
    if (table.name == svp::package::kVectorIndexTableName) {
      rows.push_back(values);
    }
  }
  svp::package::LogicalTableDescriptor descriptor;
  std::vector<nlohmann::json> rows;
};

// RC2 §17.5 steps 2-4: user tables, without sqlite_ tables, shadow tables and
// the vec0 vector chunk tables SQLite cannot report as shadow tables.
std::set<std::string> logical_table_names(sqlite3& database) {
  std::set<std::string> names;
  for (const auto& row : query(database, "SELECT name, type FROM pragma_table_list "
                                         "WHERE schema = 'main'")) {
    const std::string name = text_of(row[0]);
    if (name.starts_with("sqlite_") || text_of(row[1]) == "shadow" ||
        name == std::string(svp::package::kVectorIndexTableName) + "_vector_chunks00") {
      continue;
    }
    names.insert(name);
  }
  return names;
}

void test_vector_table_query_and_logical_rows() {
  TemporaryDirectory staging("svp-index-rows-vec0");
  const std::vector<TestRow> rows = rows_of_every_kind();
  stage_embeddings(staging.path, rows);
  require(svp::package::write_index_foundation(staging.path, kPackageManifest), "index written");
  auto database = open_index(staging.path);

  // Nearest-neighbour search returns the record whose vector is the query.
  const TestRow& shot = rows[3];
  const std::string probe = vector_bytes(shot.vector);
  const auto nearest = query(*database,
                             "SELECT object_id, object_type, distance FROM vector_index "
                             "WHERE embedding MATCH ? AND k = 2 ORDER BY distance",
                             [&](sqlite3_stmt* statement) {
                               sqlite3_bind_blob(statement, 1, probe.data(),
                                                 static_cast<int>(probe.size()), SQLITE_TRANSIENT);
                             });
  require(nearest.size() == 2, "k nearest rows");
  require(text_of(nearest[0][0]) == shot.row.input_ref && text_of(nearest[0][1]) == "shot_keyframe",
          "nearest row is the probe's record");
  require(std::get<double>(nearest[0][2]) < std::get<double>(nearest[1][2]),
          "the probe's own vector is nearest");

  // The vec0 storage the validator excludes exists under its fixed name.
  require(query(*database, "SELECT 1 FROM sqlite_schema WHERE name = 'vector_index_vector_chunks00'")
                  .size() == 1,
          "vec0 vector chunk table");

  // rowid is the vector table's first logical column and orders its rows.
  const auto tables = logical_table_names(*database);
  VectorTableVisitor visitor;
  svp::package::visit_logical_row_stream(*database, tables, visitor);
  require(!visitor.descriptor.column_names.empty() &&
              visitor.descriptor.column_names.front() == "rowid" &&
              visitor.descriptor.primary_key_columns.empty(),
          "rowid is the first vector table column");
  const std::size_t vector_row_count = query(*database, "SELECT 1 FROM vector_index").size();
  require(vector_row_count > 0 && visitor.rows.size() == vector_row_count,
          "every vector row in the stream");
  for (std::size_t index = 0; index < visitor.rows.size(); ++index) {
    require(visitor.rows[index].at(0) == nlohmann::json::array({"integer", index + 1}),
            "vector rows ordered by rowid");
  }

  // A read-only reader reproduces the builder's logical row stream.
  const auto manifest = read_index_manifest(staging.path);
  const auto stream = svp::package::compute_logical_row_stream_summary(*database, tables);
  require(stream.blake3 == manifest.at("logical_rows_blake3").get<std::string>(),
          "logical row stream reproduces from a read-only connection");
  require(stream.table_count == manifest.at("table_count").get<std::uint64_t>() &&
              stream.row_count == manifest.at("row_count").get<std::uint64_t>(),
          "logical table and row counts reproduce");
  std::cout << "test_vector_table_query_and_logical_rows: passed\n";
}

void test_unresolvable_records_fail_the_index() {
  auto fails_after = [](const std::function<void(std::vector<nlohmann::json>&)>& corrupt) {
    TemporaryDirectory staging("svp-index-rows-corrupt");
    stage_embeddings(staging.path, rows_of_every_kind());
    const auto index_path = staging.path / svp::package::kEmbeddingIndexPath;
    auto records = read_jsonl(index_path);
    corrupt(records);
    write_jsonl(index_path, records);
    return !svp::package::write_index_foundation(staging.path, kPackageManifest);
  };
  require(fails_after([](auto& records) {
            records[0]["block_blake3"] = std::string(64, '0');
          }),
          "a digest that differs from the block header fails the index");
  require(fails_after([](auto& records) { records[0]["block_offset"] = 1; }),
          "a record without a block at its offset fails the index");
  require(fails_after([](auto& records) { records[0]["embedding_set_id"] = "embedset_absent"; }),
          "an undeclared set fails the index");
  require(fails_after([](auto& records) { records[0]["input_kind"] = "unknown_kind"; }),
          "an unknown input kind fails the index");
  require(fails_after([](auto& records) {
            for (auto& record : records) {
              if (record.contains("sample_time_us")) {
                record.erase("sample_time_us");
                return;
              }
            }
          }),
          "a point record without its sample time fails the index");
  std::cout << "test_unresolvable_records_fail_the_index: passed\n";
}

}  // namespace

int main() {
  try {
    test_rows_for_every_input_kind();
    test_point_and_interval_times();
    test_rowids_do_not_depend_on_append_order();
    test_canonical_block_manifest_bytes();
    test_index_manifest_block_digest();
    test_binary_blocks_match_the_block_manifest();
    test_vector_table_query_and_logical_rows();
    test_unresolvable_records_fail_the_index();
  } catch (const std::exception& error) {
    std::cerr << "embedding index rows test failed: " << error.what() << "\n";
    return 1;
  }
  std::cout << "All embedding index rows tests passed.\n";
  return 0;
}
