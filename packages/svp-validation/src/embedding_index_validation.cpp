#include "embedding_index_validation.hpp"

#include "blake3_digest.hpp"
#include "digest_hex.hpp"
#include "embedding_finding_aggregator.hpp"
#include "embedding_vector_reader.hpp"
#include "json_record_fields.hpp"
#include "sqlite_index_access.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/transcript_chunk_records.hpp"
#include "svp/package/vector_index_table.hpp"
#include "vec0_storage_tables.hpp"

#include <sqlite3.h>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace svp::validation {
namespace {

// Object and block types of embedding index rows (RC2 §17.2 item 4, §17.3).
constexpr std::string_view kEmbeddingObjectType = "embedding";
constexpr std::string_view kChunkObjectType = "transcript_chunk";
constexpr std::string_view kEmbeddingBlockType = "embedding";
constexpr std::string_view kIndexSqliteEntry = "index/index.sqlite";

std::string table_path(std::string_view table) {
  return entry_report_path(kIndexSqliteEntry) + "#" + std::string{table};
}

std::unique_ptr<sqlite3_stmt, StatementDeleter> prepare(sqlite3& database,
                                                       const std::string& sql) {
  sqlite3_stmt* raw = nullptr;
  if (sqlite3_prepare_v2(&database, sql.c_str(), -1, &raw, nullptr) != SQLITE_OK) {
    throw std::runtime_error(sqlite3_errmsg(&database));
  }
  return std::unique_ptr<sqlite3_stmt, StatementDeleter>{raw};
}

bool step(sqlite3& database, sqlite3_stmt& statement) {
  const auto status = sqlite3_step(&statement);
  if (status == SQLITE_ROW) {
    return true;
  }
  if (status != SQLITE_DONE) {
    throw std::runtime_error(sqlite3_errmsg(&database));
  }
  return false;
}

std::optional<std::string> column_text(sqlite3_stmt& statement, int column) {
  if (sqlite3_column_type(&statement, column) != SQLITE_TEXT) {
    return std::nullopt;
  }
  return std::string{reinterpret_cast<const char*>(sqlite3_column_text(&statement, column))};
}

std::optional<std::int64_t> column_integer(sqlite3_stmt& statement, int column) {
  if (sqlite3_column_type(&statement, column) != SQLITE_INTEGER) {
    return std::nullopt;
  }
  return sqlite3_column_int64(&statement, column);
}

struct ObjectRow {
  std::optional<std::string> object_type;
  std::optional<std::int64_t> start_us;
  std::optional<std::int64_t> end_us;
  std::optional<std::string> json_path;

  bool operator==(const ObjectRow&) const = default;
};

struct BlockRow {
  std::optional<std::string> block_type;
  std::optional<std::string> block_file;
  std::vector<std::optional<std::int64_t>> integers;
  std::optional<std::string> payload_blake3;
  std::optional<std::string> header_blake3;
  std::optional<std::string> block_blake3;

  bool operator==(const BlockRow&) const = default;
};

struct VectorRow {
  std::optional<std::string> object_id;
  std::optional<std::string> object_type;
  std::optional<std::string> embedding_set_id;
  std::optional<std::int64_t> start_us;
  std::optional<std::int64_t> end_us;

  bool operator==(const VectorRow&) const = default;
};

// A stored vector as its size and digest: holding the bytes of every row would
// cost memory in proportion to what the table claims to hold.
struct VectorBlob {
  std::size_t size = 0;
  std::array<std::uint8_t, 32> digest{};
};

class IndexComparison {
 public:
  IndexComparison(sqlite3& database,
                  const std::set<std::string>& table_names,
                  const EmbeddingRecordSet& records,
                  EmbeddingSourceLayers& layers,
                  EmbeddingFindingAggregator& findings)
      : database_(database),
        table_names_(table_names),
        records_(records),
        findings_(findings) {
    for (const auto& row : records.rows) {
      const auto time = embedding_index_time(row);
      if (row.id.empty() || !time.has_value()) {
        // An embedding row without a usable time is already invalid; its
        // index rows are neither required nor reported as extra.
        unchecked_ids_.insert(row.id);
        continue;
      }
      expected_objects_[row.id] = ObjectRow{std::string{kEmbeddingObjectType}, time->start_us,
                                            time->end_us,
                                            std::string{svp::package::kEmbeddingIndexPath}};
    }
    const auto& chunks = layers.layer(svp::package::kTranscriptChunksPath, "id");
    for (const auto& record : chunks.records) {
      const auto id = json_string_field(record.value, "id");
      if (!id.has_value()) {
        continue;
      }
      expected_objects_[*id] = ObjectRow{std::string{kChunkObjectType},
                                         json_integer_field(record.value, "start_us"),
                                         json_integer_field(record.value, "end_us"),
                                         std::string{svp::package::kTranscriptChunksPath}};
    }
  }

  // Without readable embedding rows there is nothing authoritative to compare
  // embedding index rows with; the unreadable index is the primary finding
  // (RC2 §23.6). Transcript chunk rows are still compared.
  void run() {
    guarded("objects", [this] { compare_objects(); });
    guarded("temporal_spans", [this] { compare_spans(); });
    if (!records_.rows_readable) {
      return;
    }
    guarded("binary_blocks", [this] { compare_blocks(); });
    guarded(svp::package::kVectorIndexTableName, [this] { compare_vectors(); });
  }

 private:
  void mismatch(std::string_view table, std::string cause, std::string subject) {
    findings_.add(kCodeEmbeddingIndexMismatch, table_path(table), std::move(cause),
                  std::move(subject));
  }

  // Whether a locator row of `object_type` must belong to a record compared
  // here: chunk rows always, embedding rows only when the embedding index was
  // read, and rows of other layers never.
  [[nodiscard]] bool needs_record(const std::optional<std::string>& object_type) const {
    return object_type == kChunkObjectType ||
           (records_.rows_readable && object_type == kEmbeddingObjectType);
  }

  template <typename Check>
  void guarded(std::string_view table, Check check) {
    if (!table_names_.contains(std::string{table})) {
      return;  // A missing required table keeps its schema finding.
    }
    try {
      check();
    } catch (const std::exception& error) {
      mismatch(table, std::string{"embedding rows cannot be read: "} + error.what(), "");
    }
  }

  // IDs are unique within a package (RC2 §8), but nothing makes them so in a
  // table whose declaration leaves out the primary key. Each comparison
  // therefore keeps every row of an ID it expects, whatever type the row
  // claims, and accepts exactly one. Rows of other layers have IDs of their own
  // and are left alone.
  void compare_objects() {
    std::map<std::string, std::vector<ObjectRow>> actual;
    auto statement = prepare(database_,
                             "SELECT object_id, object_type, start_us, end_us, json_path "
                             "FROM objects");
    while (step(database_, *statement)) {
      keep_locator_row(actual, column_text(*statement, 0).value_or(""),
                       ObjectRow{column_text(*statement, 1), column_integer(*statement, 2),
                                 column_integer(*statement, 3), column_text(*statement, 4)});
    }
    for (const auto& [id, expected] : expected_objects_) {
      const auto found = actual.find(id);
      if (found == actual.end()) {
        mismatch("objects", "required objects row is missing", id);
      } else if (found->second.size() != 1 || found->second.front() != expected) {
        mismatch("objects", "objects rows differ from the record", id);
      }
    }
    for (const auto& [id, rows] : actual) {
      if (!expected_objects_.contains(id) && !unchecked_ids_.contains(id)) {
        mismatch("objects", "objects row has no embedding or chunk record", id);
      }
    }
  }

  void keep_locator_row(std::map<std::string, std::vector<ObjectRow>>& rows, std::string id,
                        ObjectRow row) const {
    if (expected_objects_.contains(id) || needs_record(row.object_type)) {
      rows[std::move(id)].push_back(std::move(row));
    }
  }

  void compare_spans() {
    std::map<std::string, std::vector<ObjectRow>> actual;
    auto statement = prepare(database_,
                             "SELECT object_id, object_type, start_us, end_us "
                             "FROM temporal_spans");
    while (step(database_, *statement)) {
      keep_locator_row(actual, column_text(*statement, 0).value_or(""),
                       ObjectRow{column_text(*statement, 1), column_integer(*statement, 2),
                                 column_integer(*statement, 3), std::nullopt});
    }
    for (const auto& [id, expected] : expected_objects_) {
      auto span = expected;
      span.json_path.reset();
      const auto found = actual.find(id);
      if (found == actual.end()) {
        mismatch("temporal_spans", "required temporal_spans row is missing", id);
      } else if (found->second.size() != 1 || found->second.front() != span) {
        mismatch("temporal_spans", "temporal_spans rows differ from the record", id);
      }
    }
    for (const auto& [id, rows] : actual) {
      if (!expected_objects_.contains(id) && !unchecked_ids_.contains(id)) {
        mismatch("temporal_spans", "temporal_spans row has no embedding or chunk record", id);
      }
    }
  }

  void compare_blocks() {
    std::map<std::string, BlockRow> expected;
    std::set<std::string> unchecked = unchecked_ids_;
    for (const auto& row : records_.rows) {
      const auto time = embedding_index_time(row);
      if (!row.block.has_value() || !time.has_value()) {
        // Without a verified block the row keeps its record finding.
        unchecked.insert(row.id);
        continue;
      }
      const auto& header = *row.block;
      const auto header_digest = digest_hex(header.header_blake3);
      // Embedding blocks are non-frame blocks: the header's start_frame
      // sentinel has no SQLite INTEGER value, so both frame columns are NULL.
      expected[row.id] = BlockRow{
          .block_type = std::string{kEmbeddingBlockType},
          .block_file = std::string{svp::package::kEmbeddingBlocksPath},
          .integers = {static_cast<std::int64_t>(header.offset),
                       static_cast<std::int64_t>(header.header_size + header.compressed_size),
                       static_cast<std::int64_t>(header.offset + header.header_size),
                       static_cast<std::int64_t>(header.uncompressed_size),
                       static_cast<std::int64_t>(header.compressed_size), header.extent_0,
                       header.extent_1, header.extent_2, header.dtype, std::nullopt,
                       std::nullopt, time->start_us, time->end_us},
          .payload_blake3 = digest_hex(header.payload_blake3),
          .header_blake3 = header_digest,
          .block_blake3 = header_digest,
      };
    }

    std::map<std::string, std::vector<BlockRow>> actual;
    auto statement = prepare(
        database_,
        "SELECT block_id, block_file, block_offset, block_length, payload_offset, "
        "uncompressed_size, compressed_size, extent_0, extent_1, extent_2, dtype, start_frame, "
        "frame_count, start_us, end_us, payload_blake3, header_blake3, block_blake3, block_type "
        "FROM binary_blocks");
    while (step(database_, *statement)) {
      auto id = column_text(*statement, 0).value_or("");
      BlockRow row{.block_type = column_text(*statement, 18),
                   .block_file = column_text(*statement, 1)};
      if (row.block_type != kEmbeddingBlockType && !expected.contains(id)) {
        continue;
      }
      for (int column = 2; column <= 14; ++column) {
        row.integers.push_back(column_integer(*statement, column));
      }
      row.payload_blake3 = column_text(*statement, 15);
      row.header_blake3 = column_text(*statement, 16);
      row.block_blake3 = column_text(*statement, 17);
      actual[std::move(id)].push_back(std::move(row));
    }
    for (const auto& [id, row] : expected) {
      const auto found = actual.find(id);
      if (found == actual.end()) {
        mismatch("binary_blocks", "required binary_blocks row is missing", id);
      } else if (found->second.size() != 1 || found->second.front() != row) {
        mismatch("binary_blocks", "binary_blocks rows differ from the verified block and record",
                 id);
      }
    }
    for (const auto& [id, rows] : actual) {
      if (!expected.contains(id) && !unchecked.contains(id)) {
        mismatch("binary_blocks", "embedding binary_blocks row has no embedding record", id);
      }
    }
  }

  void compare_vectors() {
    const auto table = std::string{svp::package::kVectorIndexTableName};
    const auto dimension = svp::package::kVectorIndexDimension;
    std::vector<const EmbeddingRowRecord*> expected;
    for (const auto& row : records_.rows) {
      const auto* set = records_.find_set(row.set_id);
      if (set != nullptr && set->dimension == static_cast<std::int64_t>(dimension)) {
        expected.push_back(&row);
      }
    }

    const auto columns = vec0_vector_columns(database_, table);
    if (columns.size() != 1 || columns.front().dimension != dimension) {
      if (!expected.empty()) {
        mismatch(table, "vector_index is not a vec0 table of the declared dimension", "");
      }
      return;
    }

    std::map<std::int64_t, std::pair<VectorRow, VectorBlob>> actual;
    auto statement = prepare(database_, "SELECT rowid, embedding, object_id, object_type, "
                                        "embedding_set_id, start_us, end_us FROM " + table);
    while (step(database_, *statement)) {
      const auto* blob = static_cast<const std::byte*>(sqlite3_column_blob(statement.get(), 1));
      const auto size = static_cast<std::size_t>(sqlite3_column_bytes(statement.get(), 1));
      actual[sqlite3_column_int64(statement.get(), 0)] = {
          VectorRow{column_text(*statement, 2), column_text(*statement, 3),
                    column_text(*statement, 4), column_integer(*statement, 5),
                    column_integer(*statement, 6)},
          VectorBlob{.size = size, .digest = blake3_of({blob, size})}};
    }

    // RC2 §17.5: the rowid is the 1-based position of the record among the
    // records of the table's dimension, in index file order.
    for (std::size_t position = 0; position < expected.size(); ++position) {
      const auto& record = *expected[position];
      const auto rowid = static_cast<std::int64_t>(position + 1);
      const auto found = actual.find(rowid);
      if (found == actual.end()) {
        mismatch(table, "required vector_index row is missing", record.id);
        continue;
      }
      const auto time = embedding_index_time(record);
      const VectorRow wanted{record.input_ref, record.input_kind_name, record.set_id,
                             time ? std::optional{time->start_us} : std::nullopt,
                             time ? std::optional{time->end_us} : std::nullopt};
      if (found->second.first != wanted) {
        mismatch(table, "vector_index row differs from its record", record.id);
      }
      if (record.vector_digest.has_value()) {
        const auto& blob = found->second.second;
        if (blob.size != dimension * kFloat32Bytes || blob.digest != *record.vector_digest) {
          mismatch(table, "vector_index embedding differs from the decoded block vector",
                   record.id);
        }
      }
    }
    for (const auto& [rowid, row] : actual) {
      if (rowid < 1 || static_cast<std::size_t>(rowid) > expected.size()) {
        mismatch(table, "vector_index row has no embedding record of the table's dimension",
                 row.first.object_id.value_or(std::to_string(rowid)));
      }
    }
  }

  sqlite3& database_;
  const std::set<std::string>& table_names_;
  const EmbeddingRecordSet& records_;
  EmbeddingFindingAggregator& findings_;
  std::map<std::string, ObjectRow> expected_objects_;
  std::set<std::string> unchecked_ids_;
};

}  // namespace

void add_embedding_index_findings(ValidationReport& report,
                                  const ValidationCodeRegistry& registry,
                                  sqlite3& database,
                                  const std::set<std::string>& table_names,
                                  const EmbeddingRecordSet& records,
                                  EmbeddingSourceLayers& layers) {
  EmbeddingFindingAggregator findings;
  IndexComparison{database, table_names, records, layers, findings}.run();
  findings.flush(report, registry);
}

}  // namespace svp::validation
