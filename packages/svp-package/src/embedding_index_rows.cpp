#include "embedding_index_rows.hpp"

#include "binary_block_rows.hpp"
#include "index_record_fields.hpp"
#include "index_row_insert.hpp"
#include "staged_jsonl_reader.hpp"
#include "verified_block_stream.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/package/vector_index_table.hpp"

#include <nlohmann/json.hpp>

#include <bit>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace svp::package {
namespace {

// vec0 reads a vector BLOB as native float32 and RC2 §17.2 stores it
// little-endian, so the decoded block bytes are bound unchanged only on a
// little-endian host, which every supported platform is.
static_assert(std::endian::native == std::endian::little,
              "vector_index BLOBs are bound as little-endian float32 block bytes");

// RC2 §17.2 item 4 object types.
constexpr std::string_view kChunkObjectType = "transcript_chunk";
constexpr std::string_view kEmbeddingObjectType = "embedding";
// RC2 §17.3: binary_blocks.block_type of an embedding block.
constexpr std::string_view kEmbeddingBlockType = "embedding";
constexpr std::size_t kFloat32Bytes = sizeof(float);
static_assert(kFloat32Bytes == 4);

struct IndexTime {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

IndexTime interval_time(const nlohmann::json& record, const std::string& name) {
  return {.start_us = require_record_time(record, "start_us", name),
          .end_us = require_record_time(record, "end_us", name)};
}

// RC2 §17.2 item 1: the interval of an interval kind, sample_time_us in both
// columns for a point kind.
IndexTime embedding_time(const nlohmann::json& record, EmbeddingInputKind kind,
                         const std::string& name) {
  if (embedding_input_kind_is_point(kind)) {
    const std::int64_t sample_time_us = require_record_time(record, "sample_time_us", name);
    return {.start_us = sample_time_us, .end_us = sample_time_us};
  }
  return interval_time(record, name);
}

std::map<std::string, std::uint32_t, std::less<>> read_set_dimensions(
    const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    throw std::runtime_error("cannot read " + path.string());
  }
  const nlohmann::json document = nlohmann::json::parse(file, nullptr, false);
  const auto sets = document.is_object() ? document.find("sets") : document.end();
  if (sets == document.end() || !sets->is_array()) {
    throw std::runtime_error(path.string() + " has no sets array");
  }
  std::map<std::string, std::uint32_t, std::less<>> dimensions;
  for (const nlohmann::json& set : *sets) {
    if (!set.is_object()) {
      fail_index_record("embedding set", "is not a JSON object");
    }
    const std::string& id = require_record_string(set, "id", "embedding set");
    const std::string name = "embedding set '" + id + "'";
    const std::uint64_t dimension = require_record_count(set, "dimension", name);
    if (dimension == 0 || dimension > std::numeric_limits<std::uint32_t>::max()) {
      fail_index_record(name, "has an invalid dimension");
    }
    dimensions.emplace(id, static_cast<std::uint32_t>(dimension));
  }
  return dimensions;
}

// The little-endian float32 bytes of slot `vector_index` of the block.
std::vector<std::byte> vector_bytes(VerifiedBlockStream& blocks,
                                    const svp::blocks::BlockHeaderV1& header,
                                    std::uint64_t vector_index, const std::string& name) {
  const std::vector<std::byte> payload = blocks.payload(header, name);
  const std::size_t vector_size = static_cast<std::size_t>(header.extent_1) * kFloat32Bytes;
  const std::size_t begin = static_cast<std::size_t>(vector_index) * vector_size;
  if (payload.size() < begin + vector_size) {
    fail_index_record(name, "references a block payload shorter than its vector slot");
  }
  return {payload.begin() + static_cast<std::ptrdiff_t>(begin),
          payload.begin() + static_cast<std::ptrdiff_t>(begin + vector_size)};
}

class LocatorRows {
 public:
  explicit LocatorRows(sqlite3& database)
      : objects_(database,
                 "INSERT INTO objects (object_id, object_type, start_us, end_us, json_path) "
                 "VALUES (?, ?, ?, ?, ?)"),
        spans_(database,
               "INSERT INTO temporal_spans (object_id, object_type, start_us, end_us) "
               "VALUES (?, ?, ?, ?)") {}

  void add(const std::string& object_id, std::string_view object_type, IndexTime time,
           std::string_view json_path) {
    objects_.text(object_id).text(object_type).integer(time.start_us).integer(time.end_us)
        .text(json_path).run(object_id);
    spans_.text(object_id).text(object_type).integer(time.start_us).integer(time.end_us)
        .run(object_id);
  }

 private:
  IndexRowInsert objects_;
  IndexRowInsert spans_;
};

}  // namespace

EmbeddingIndexRowCounts write_embedding_index_rows(sqlite3& database,
                                                   const std::filesystem::path& staging_dir) {
  EmbeddingIndexRowCounts counts;
  LocatorRows locators(database);

  for (const nlohmann::json& chunk : read_staged_jsonl(staging_dir / kTranscriptChunksPath)) {
    const std::string& id = require_record_string(chunk, "id", "transcript chunk");
    locators.add(id, kChunkObjectType, interval_time(chunk, "transcript chunk '" + id + "'"),
                 kTranscriptChunksPath);
    ++counts.chunk_rows;
  }

  const std::vector<nlohmann::json> records =
      read_staged_jsonl(staging_dir / kEmbeddingIndexPath);
  if (records.empty()) {
    return counts;
  }
  const auto dimensions = read_set_dimensions(staging_dir / kEmbeddingSetsPath);
  VerifiedBlockStream blocks(staging_dir / kEmbeddingBlocksPath,
                             svp::blocks::BlockType::embedding);
  BinaryBlockRows block_rows(database);
  IndexRowInsert vector_rows(database,
                             "INSERT INTO " + std::string(kVectorIndexTableName) +
                                 " (rowid, embedding, object_id, object_type, embedding_set_id, "
                                 "start_us, end_us) VALUES (?, ?, ?, ?, ?, ?, ?)");

  for (const nlohmann::json& record : records) {
    const std::string& id = require_record_string(record, "id", "embedding record");
    const std::string name = "embedding record '" + id + "'";
    const std::string& set_id = require_record_string(record, "embedding_set_id", name);
    const std::string& kind_name = require_record_string(record, "input_kind", name);
    const std::string& input_ref = require_record_string(record, "input_ref", name);
    const auto kind = parse_embedding_input_kind(kind_name);
    if (!kind.has_value()) {
      fail_index_record(name, "has unknown input_kind '" + kind_name + "'");
    }
    const auto dimension = dimensions.find(set_id);
    if (dimension == dimensions.end()) {
      fail_index_record(name, "uses undeclared set '" + set_id + "'");
    }
    if (require_record_string(record, "block_file", name) != kEmbeddingBlocksPath) {
      fail_index_record(name, "references a block file other than " +
                                  std::string(kEmbeddingBlocksPath));
    }
    const IndexTime time = embedding_time(record, *kind, name);
    const svp::blocks::BlockHeaderV1& header = blocks.header_for(record, name);
    if (header.extent_1 != dimension->second) {
      fail_index_record(name, "references a block whose vector dimension is not its set's");
    }
    const std::uint64_t vector_index = require_record_count(record, "vector_index", name);
    if (vector_index >= header.extent_0) {
      fail_index_record(name, "has a vector_index outside its block");
    }

    locators.add(id, kEmbeddingObjectType, time, kEmbeddingIndexPath);
    ++counts.embedding_rows;

    // RC2 §17.3: an embedding block's row is keyed by its record and carries
    // the record's index times, not the header's.
    block_rows.add(id, kEmbeddingBlockType, kEmbeddingBlocksPath, header,
                   {.start_us = time.start_us, .end_us = time.end_us});
    ++counts.block_rows;

    if (dimension->second != kVectorIndexDimension) {
      continue;
    }
    const std::vector<std::byte> vector = vector_bytes(blocks, header, vector_index, name);
    const auto rowid = static_cast<std::int64_t>(counts.vector_rows + 1);
    vector_rows.integer(rowid)
        .blob(vector.data(), vector.size())
        .text(input_ref)
        .text(kind_name)
        .text(set_id)
        .integer(time.start_us)
        .integer(time.end_us)
        .run(id);
    ++counts.vector_rows;
  }
  return counts;
}

}  // namespace svp::package
