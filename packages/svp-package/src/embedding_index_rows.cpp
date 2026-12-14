#include "embedding_index_rows.hpp"

#include "staged_jsonl_reader.hpp"
#include "svp/blocks/block_payload.hpp"
#include "svp/blocks/block_stream.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/package/vector_index_table.hpp"

#include <nlohmann/json.hpp>
#include <sqlite3.h>

#include <bit>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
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

// RC2 §17.2 item 4 object types and JSON paths.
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

struct StatementDeleter {
  void operator()(sqlite3_stmt* statement) const noexcept { sqlite3_finalize(statement); }
};

// One prepared insert, bound by column position and stepped once per row.
class Insert {
 public:
  Insert(sqlite3& database, const std::string& sql) : database_(database) {
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(&database, sql.c_str(), -1, &raw, nullptr) != SQLITE_OK) {
      throw std::runtime_error("failed to prepare '" + sql + "': " + sqlite3_errmsg(&database));
    }
    statement_.reset(raw);
  }

  Insert& text(std::string_view value) {
    sqlite3_bind_text(statement_.get(), ++column_, value.data(), static_cast<int>(value.size()),
                      SQLITE_TRANSIENT);
    return *this;
  }
  Insert& integer(std::int64_t value) {
    sqlite3_bind_int64(statement_.get(), ++column_, value);
    return *this;
  }
  Insert& null() {
    sqlite3_bind_null(statement_.get(), ++column_);
    return *this;
  }
  Insert& blob(const std::byte* data, std::size_t size) {
    sqlite3_bind_blob(statement_.get(), ++column_, data, static_cast<int>(size), SQLITE_TRANSIENT);
    return *this;
  }

  void run(const std::string& row_name) {
    const int status = sqlite3_step(statement_.get());
    sqlite3_reset(statement_.get());
    sqlite3_clear_bindings(statement_.get());
    column_ = 0;
    if (status != SQLITE_DONE) {
      throw std::runtime_error("failed to write index row for " + row_name + ": " +
                               sqlite3_errmsg(&database_));
    }
  }

 private:
  sqlite3& database_;
  std::unique_ptr<sqlite3_stmt, StatementDeleter> statement_;
  int column_ = 0;
};

[[noreturn]] void fail(const std::string& name, const std::string& problem) {
  throw std::runtime_error(name + " " + problem);
}

const std::string& require_string(const nlohmann::json& record, std::string_view key,
                                  const std::string& name) {
  const auto value = record.find(key);
  if (value == record.end() || !value->is_string() || value->get_ref<const std::string&>().empty()) {
    fail(name, "has no " + std::string(key));
  }
  return value->get_ref<const std::string&>();
}

std::int64_t require_time(const nlohmann::json& record, std::string_view key,
                          const std::string& name) {
  const auto value = record.find(key);
  if (value == record.end() || !value->is_number_integer() ||
      (value->is_number_unsigned() &&
       value->get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))) {
    fail(name, "has no integer " + std::string(key));
  }
  return value->get<std::int64_t>();
}

std::uint64_t require_count(const nlohmann::json& record, std::string_view key,
                            const std::string& name) {
  const auto value = record.find(key);
  if (value == record.end() || !value->is_number_integer() ||
      (!value->is_number_unsigned() && value->get<std::int64_t>() < 0)) {
    fail(name, "has no non-negative " + std::string(key));
  }
  return value->get<std::uint64_t>();
}

// A block locator as a SQLite INTEGER; a locator past INT64_MAX cannot be stored.
std::int64_t sqlite_integer(std::uint64_t value, const std::string& name) {
  if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    fail(name, "has a block locator beyond the SQLite integer range");
  }
  return static_cast<std::int64_t>(value);
}

IndexTime interval_time(const nlohmann::json& record, const std::string& name) {
  return {.start_us = require_time(record, "start_us", name),
          .end_us = require_time(record, "end_us", name)};
}

// RC2 §17.2 item 1: the interval of an interval kind, sample_time_us in both
// columns for a point kind.
IndexTime embedding_time(const nlohmann::json& record, EmbeddingInputKind kind,
                         const std::string& name) {
  if (embedding_input_kind_is_point(kind)) {
    const std::int64_t sample_time_us = require_time(record, "sample_time_us", name);
    return {.start_us = sample_time_us, .end_us = sample_time_us};
  }
  return interval_time(record, name);
}

std::string lower_hex(const std::array<std::uint8_t, 32>& digest) {
  static constexpr char kDigits[] = "0123456789abcdef";
  std::string text;
  text.reserve(digest.size() * 2);
  for (const std::uint8_t byte : digest) {
    text.push_back(kDigits[byte >> 4U]);
    text.push_back(kDigits[byte & 0x0FU]);
  }
  return text;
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
    const std::string name = "embedding set";
    if (!set.is_object()) {
      fail(name, "is not a JSON object");
    }
    const std::string& id = require_string(set, "id", name);
    const std::uint64_t dimension = require_count(set, "dimension", "embedding set '" + id + "'");
    if (dimension == 0 || dimension > std::numeric_limits<std::uint32_t>::max()) {
      fail("embedding set '" + id + "'", "has an invalid dimension");
    }
    dimensions.emplace(id, static_cast<std::uint32_t>(dimension));
  }
  return dimensions;
}

// The committed embedding block stream, with every header parsed and both
// digests verified before any row references it.
class EmbeddingBlocks {
 public:
  explicit EmbeddingBlocks(const std::filesystem::path& path)
      : path_(path), file_(path, std::ios::binary) {
    if (!file_) {
      throw std::runtime_error("cannot read " + path.string());
    }
    svp::blocks::ParseOptions options;
    options.required_block_type = svp::blocks::BlockType::embedding;
    options.verify_hashes = true;
    // Each referenced payload is decompressed (and its size checked) when its
    // vector is read, so the parse does not decompress them again.
    options.verify_zstd_decompression = false;
    options.allow_empty = true;
    const auto result = svp::blocks::parse_block_stream(
        std::filesystem::file_size(path), options,
        [this](std::byte* output, std::size_t byte_count, std::string& error) {
          file_.read(reinterpret_cast<char*>(output), static_cast<std::streamsize>(byte_count));
          if (file_.gcount() != static_cast<std::streamsize>(byte_count)) {
            error = "unexpected end of " + path_.string();
            return false;
          }
          return true;
        });
    if (!result.issues.empty()) {
      throw std::runtime_error(path.string() + " block at offset " +
                               std::to_string(result.issues.front().offset) +
                               " is invalid: " + result.issues.front().message);
    }
    for (const svp::blocks::BlockHeaderV1& header : result.blocks) {
      headers_.emplace(header.offset, header);
    }
  }

  // The verified header of `record`'s block, after checking every locator
  // and digest the record states against it.
  const svp::blocks::BlockHeaderV1& header_for(const nlohmann::json& record,
                                               std::uint32_t dimension,
                                               const std::string& name) const {
    const std::uint64_t block_offset = require_count(record, "block_offset", name);
    const auto found = headers_.find(block_offset);
    if (found == headers_.end()) {
      fail(name, "references no block at offset " + std::to_string(block_offset));
    }
    const svp::blocks::BlockHeaderV1& header = found->second;
    const bool locators_match =
        require_count(record, "block_length", name) == header.header_size + header.compressed_size &&
        require_count(record, "payload_offset", name) == header.offset + header.header_size &&
        require_count(record, "uncompressed_size", name) == header.uncompressed_size &&
        require_count(record, "compressed_size", name) == header.compressed_size;
    if (!locators_match) {
      fail(name, "has block locators that differ from its block header");
    }
    if (require_string(record, "payload_blake3", name) != lower_hex(header.payload_blake3) ||
        require_string(record, "block_blake3", name) != lower_hex(header.header_blake3)) {
      fail(name, "has block digests that differ from its block header");
    }
    if (header.extent_1 != dimension) {
      fail(name, "references a block whose vector dimension is not its set's dimension");
    }
    if (require_count(record, "vector_index", name) >= header.extent_0) {
      fail(name, "has a vector_index outside its block");
    }
    return header;
  }

  // The little-endian float32 bytes of slot `vector_index` of `header`'s block.
  std::vector<std::byte> vector_bytes(const svp::blocks::BlockHeaderV1& header,
                                      std::uint64_t vector_index, const std::string& name) {
    std::vector<std::byte> compressed(header.compressed_size);
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(header.offset + header.header_size));
    file_.read(reinterpret_cast<char*>(compressed.data()),
               static_cast<std::streamsize>(compressed.size()));
    if (file_.gcount() != static_cast<std::streamsize>(compressed.size())) {
      fail(name, "references a block payload past the end of " + path_.string());
    }
    std::vector<std::byte> payload = svp::blocks::decompress_block_payload(
        compressed.data(), header.compressed_size, header.uncompressed_size);
    const std::size_t vector_size = static_cast<std::size_t>(header.extent_1) * kFloat32Bytes;
    const std::size_t begin = static_cast<std::size_t>(vector_index) * vector_size;
    if (payload.size() < begin + vector_size) {
      fail(name, "references a block payload shorter than its vector slot");
    }
    return {payload.begin() + static_cast<std::ptrdiff_t>(begin),
            payload.begin() + static_cast<std::ptrdiff_t>(begin + vector_size)};
  }

 private:
  std::filesystem::path path_;
  std::ifstream file_;
  std::map<std::uint64_t, svp::blocks::BlockHeaderV1> headers_;
};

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
  Insert objects_;
  Insert spans_;
};

}  // namespace

EmbeddingIndexRowCounts write_embedding_index_rows(sqlite3& database,
                                                   const std::filesystem::path& staging_dir) {
  EmbeddingIndexRowCounts counts;
  LocatorRows locators(database);

  for (const nlohmann::json& chunk : read_staged_jsonl(staging_dir / kTranscriptChunksPath)) {
    const std::string name = "transcript chunk";
    const std::string& id = require_string(chunk, "id", name);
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
  EmbeddingBlocks blocks(staging_dir / kEmbeddingBlocksPath);
  Insert block_rows(database,
                    "INSERT INTO binary_blocks (block_id, block_type, block_file, block_offset, "
                    "block_length, payload_offset, uncompressed_size, compressed_size, extent_0, "
                    "extent_1, extent_2, dtype, start_frame, frame_count, start_us, end_us, "
                    "payload_blake3, header_blake3, block_blake3) "
                    "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
  Insert vector_rows(database,
                     "INSERT INTO " + std::string(kVectorIndexTableName) +
                         " (rowid, embedding, object_id, object_type, embedding_set_id, "
                         "start_us, end_us) VALUES (?, ?, ?, ?, ?, ?, ?)");

  for (const nlohmann::json& record : records) {
    const std::string& id = require_string(record, "id", "embedding record");
    const std::string name = "embedding record '" + id + "'";
    const std::string& set_id = require_string(record, "embedding_set_id", name);
    const std::string& kind_name = require_string(record, "input_kind", name);
    const std::string& input_ref = require_string(record, "input_ref", name);
    const auto kind = parse_embedding_input_kind(kind_name);
    if (!kind.has_value()) {
      fail(name, "has unknown input_kind '" + kind_name + "'");
    }
    const auto dimension = dimensions.find(set_id);
    if (dimension == dimensions.end()) {
      fail(name, "uses undeclared set '" + set_id + "'");
    }
    if (require_string(record, "block_file", name) != kEmbeddingBlocksPath) {
      fail(name, "references a block file other than " + std::string(kEmbeddingBlocksPath));
    }
    const IndexTime time = embedding_time(record, *kind, name);
    const svp::blocks::BlockHeaderV1& header = blocks.header_for(record, dimension->second, name);

    locators.add(id, kEmbeddingObjectType, time, kEmbeddingIndexPath);
    ++counts.embedding_rows;

    // Embedding blocks are non-frame blocks (RC2 §14.5): the header's
    // UINT64_MAX start_frame sentinel has no SQLite INTEGER value, so both
    // frame columns are NULL.
    const std::string header_digest = lower_hex(header.header_blake3);
    block_rows.text(id)
        .text(kEmbeddingBlockType)
        .text(kEmbeddingBlocksPath)
        .integer(sqlite_integer(header.offset, name))
        .integer(sqlite_integer(header.header_size + header.compressed_size, name))
        .integer(sqlite_integer(header.offset + header.header_size, name))
        .integer(sqlite_integer(header.uncompressed_size, name))
        .integer(sqlite_integer(header.compressed_size, name))
        .integer(header.extent_0)
        .integer(header.extent_1)
        .integer(header.extent_2)
        .integer(header.dtype)
        .null()
        .null()
        .integer(time.start_us)
        .integer(time.end_us)
        .text(lower_hex(header.payload_blake3))
        .text(header_digest)
        .text(header_digest)
        .run(id);
    ++counts.block_rows;

    if (dimension->second != kVectorIndexDimension) {
      continue;
    }
    const std::vector<std::byte> vector =
        blocks.vector_bytes(header, require_count(record, "vector_index", name), name);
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
