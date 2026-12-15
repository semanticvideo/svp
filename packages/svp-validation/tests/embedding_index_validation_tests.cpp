// RC2 §17.2, §17.3, §17.5 step 4 and §23.6 rule 6: SQLite embedding rows
// against the authoritative records, and vec0 storage-table exclusion.

#include "embedding_test_package.hpp"

#include "sqlite_index_access.hpp"
#include "svp/package/vector_index_table.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report_json.hpp"

#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/transcript_chunk_records.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <functional>
#include <iostream>
#include <memory>

namespace {

using namespace svp::validation;
using namespace svp::validation::test;

const std::string kSqlitePath = "/index/index.sqlite#";

void execute(sqlite3& database, const std::string& sql) {
  char* error = nullptr;
  const int status = sqlite3_exec(&database, sql.c_str(), nullptr, nullptr, &error);
  const std::string message = error == nullptr ? "" : error;
  sqlite3_free(error);
  require(status == SQLITE_OK, sql + ": " + message);
}

std::vector<ValidationFinding> findings_after(const std::string& name, const std::string& sql) {
  return embedding_findings(build_and_validate(
      name, {.rows = complete_rows(), .edit_index = [sql](sqlite3& database) {
               execute(database, sql);
             }}));
}

void test_written_index_matches_its_records() {
  const auto report = build_and_validate("index-complete", {.rows = complete_rows()});
  require(!has_code(embedding_findings(report), kCodeEmbeddingIndexMismatch),
          "the written index matches its records");
  require(std::none_of(report.errors.begin(), report.errors.end(),
                       [](const ValidationFinding& finding) {
                         return finding.code == kCodeIndexLogicalMismatch;
                       }),
          "vec0 storage tables do not disturb the logical row stream");
}

void test_index_rows_differing_from_records_mismatch() {
  const auto text_id = text_observation_row().row.id;
  const auto shot_id = shot_keyframe_row().row.id;

  require(has_finding(findings_after("objects-time", "UPDATE objects SET end_us = end_us + 1 "
                                                     "WHERE object_id = '" + text_id + "'"),
                      kCodeEmbeddingIndexMismatch, kSqlitePath + "objects"),
          "an objects row with another time mismatches");
  require(has_finding(findings_after("spans-missing", "DELETE FROM temporal_spans "
                                                      "WHERE object_id = '" + shot_id + "'"),
                      kCodeEmbeddingIndexMismatch, kSqlitePath + "temporal_spans"),
          "a missing temporal_spans row mismatches");
  require(has_finding(findings_after("blocks-frame", "UPDATE binary_blocks SET start_frame = 0, "
                                                     "frame_count = 1 WHERE block_type = "
                                                     "'embedding'"),
                      kCodeEmbeddingIndexMismatch, kSqlitePath + "binary_blocks"),
          "frame columns on an embedding block row mismatch");
  require(has_finding(findings_after("vector-missing", "DELETE FROM vector_index WHERE rowid = 2"),
                      kCodeEmbeddingIndexMismatch, kSqlitePath + "vector_index"),
          "a missing vector row mismatches");
  require(has_finding(findings_after("vector-ref", "UPDATE vector_index SET object_id = "
                                                   "'shot_000009' WHERE rowid = 1"),
                      kCodeEmbeddingIndexMismatch, kSqlitePath + "vector_index"),
          "a vector row naming another input mismatches");
  require(has_finding(findings_after("vector-extra",
                                     "INSERT INTO vector_index (rowid, embedding, object_id, "
                                     "object_type, embedding_set_id, start_us, end_us) SELECT 3, "
                                     "embedding, object_id, object_type, embedding_set_id, "
                                     "start_us, end_us FROM vector_index WHERE rowid = 1"),
                      kCodeEmbeddingIndexMismatch, kSqlitePath + "vector_index"),
          "a vector row past the records of the table's dimension mismatches");
}

// Replaces `table` by a copy without its primary key, in which a changed copy
// of every embedding row precedes the row itself.
std::string repeat_rows_sql(const std::string& table, const std::string& id_column,
                            const std::string& type_column) {
  const std::string embeddings = " WHERE " + type_column + " = 'embedding'";
  return "ALTER TABLE " + table + " RENAME TO original; "
         "CREATE TABLE " + table + " AS SELECT * FROM original" + embeddings + "; "
         "UPDATE " + table + " SET end_us = end_us + 1; "
         "INSERT INTO " + table + " SELECT * FROM original ORDER BY " + id_column + "; "
         "DROP TABLE original";
}

void test_repeated_index_rows_mismatch() {
  for (const auto& [table, id_column, type_column] :
       {std::array<std::string, 3>{"objects", "object_id", "object_type"},
        std::array<std::string, 3>{"temporal_spans", "object_id", "object_type"},
        std::array<std::string, 3>{"binary_blocks", "block_id", "block_type"}}) {
    require(has_finding(findings_after("repeated-" + table,
                                       repeat_rows_sql(table, id_column, type_column)),
                        kCodeEmbeddingIndexMismatch, kSqlitePath + table),
            "a wrong " + table + " row is found when a right one with its ID follows");
  }
}

// Replaces `table` by a copy without its primary key and adds a copy of every
// embedding row that claims another type, under the ID `new_id` gives it.
std::string add_rows_of_another_type_sql(const std::string& table, const std::string& id_column,
                                         const std::string& type_column,
                                         const std::string& new_id) {
  const std::string embeddings = " WHERE " + type_column + " = 'embedding'";
  return "CREATE TABLE copied AS SELECT * FROM " + table + "; "
         "CREATE TABLE added AS SELECT * FROM " + table + embeddings + "; "
         "UPDATE added SET " + type_column + " = 'other', " + id_column + " = " + new_id + "; "
         "INSERT INTO copied SELECT * FROM added; "
         "DROP TABLE added; DROP TABLE " + table + "; "
         "ALTER TABLE copied RENAME TO " + table;
}

// RC2 §8: an ID is unique within the package, so a second row of an embedding
// or chunk ID is wrong whatever layer it claims, and a row of another layer
// has an ID of its own.
void test_rows_of_an_id_under_another_type_mismatch() {
  for (const auto& [table, id_column, type_column] :
       {std::array<std::string, 3>{"objects", "object_id", "object_type"},
        std::array<std::string, 3>{"temporal_spans", "object_id", "object_type"},
        std::array<std::string, 3>{"binary_blocks", "block_id", "block_type"}}) {
    require(has_finding(findings_after("other-type-" + table,
                                       add_rows_of_another_type_sql(table, id_column, type_column,
                                                                    id_column)),
                        kCodeEmbeddingIndexMismatch, kSqlitePath + table),
            "a second " + table + " row of an embedding ID is found under another type");
    require(!has_finding(findings_after("other-layer-" + table,
                                        add_rows_of_another_type_sql(table, id_column, type_column,
                                                                     "'other_' || " + id_column)),
                         kCodeEmbeddingIndexMismatch, kSqlitePath + table),
            table + " rows of another layer with their own IDs are left alone");
  }
}

// SQLite stores any bytes as text, and a finding names the row they are in.
void test_row_id_that_is_not_utf8_is_reported() {
  const auto report = build_and_validate(
      "objects-not-utf8", {.rows = complete_rows(), .edit_index = [](sqlite3& database) {
                             execute(database, "UPDATE objects SET object_id = CAST(X'ff66' AS "
                                               "TEXT) WHERE object_id = '" +
                                                   text_observation_row().row.id + "'");
                           }});
  require(has_finding(embedding_findings(report), kCodeEmbeddingIndexMismatch,
                      kSqlitePath + "objects"),
          "a row whose ID is not text in UTF-8 mismatches");
  const nlohmann::json json = report;
  require(nlohmann::json::parse(json.dump()).at("errors").size() == report.errors.size(),
          "its report serializes with every finding");
}

void test_vector_differing_from_its_block_mismatches() {
  const auto other = unit_vector(svp::package::kVectorIndexDimension, 99);
  const auto findings = embedding_findings(build_and_validate(
      "vector-bytes", {.rows = complete_rows(), .edit_index = [&](sqlite3& database) {
                         sqlite3_stmt* raw = nullptr;
                         require(sqlite3_prepare_v2(&database,
                                                    "UPDATE vector_index SET embedding = ? "
                                                    "WHERE rowid = 1",
                                                    -1, &raw, nullptr) == SQLITE_OK,
                                 "prepare vector update");
                         sqlite3_bind_blob(raw, 1, other.data(),
                                           static_cast<int>(other.size() * sizeof(float)),
                                           SQLITE_TRANSIENT);
                         const int status = sqlite3_step(raw);
                         sqlite3_finalize(raw);
                         require(status == SQLITE_DONE, "update vector");
                       }}));
  require(has_finding(findings, kCodeEmbeddingIndexMismatch, kSqlitePath + "vector_index"),
          "a vector differing from its decoded block mismatches");
}

void test_only_vec0_vector_storage_tables_are_excluded() {
  sqlite3* raw = nullptr;
  require(sqlite3_open(":memory:", &raw) == SQLITE_OK, "open database");
  std::unique_ptr<sqlite3, SqliteDeleter> database{raw};
  svp::package::register_vector_index_module(*database);
  execute(*database, svp::package::vector_index_create_sql());
  // A regular table that only looks like a storage table of a second vector
  // column the declaration does not have.
  execute(*database, "CREATE TABLE vector_index_vector_chunks01 (value INTEGER)");

  const auto names = read_user_table_names(*database);
  require(names.contains("vector_index"), "the vec0 table itself is listed");
  require(!names.contains("vector_index_vector_chunks00"), "its vector storage table is not");
  require(names.contains("vector_index_vector_chunks01"), "a planted look-alike table still is");
}

bool has_manifest_digest_finding(const ValidationReport& report) {
  return std::any_of(report.errors.begin(), report.errors.end(),
                     [](const ValidationFinding& finding) {
                       return finding.code == kCodeIndexManifestInvalid &&
                              finding.path == "/index/index_manifest.json#/created_from/"
                                              "binary_blocks_manifest_blake3";
                     });
}

// Rewrites the first committed embedding record after the index is written.
std::function<void(const std::filesystem::path&)> edit_first_record(
    std::function<void(nlohmann::json&)> edit) {
  return [edit](const std::filesystem::path& staging) {
    const auto path = staging / svp::package::kEmbeddingIndexPath;
    auto records = read_jsonl(path);
    edit(records.front());
    write_jsonl(path, records);
  };
}

void test_block_manifest_digest_is_recomputed() {
  require(!has_manifest_digest_finding(
              build_and_validate("manifest-digest-complete", {.rows = complete_rows()})),
          "the written block manifest digest matches the block index records");

  const auto replace_digest = [](const std::filesystem::path& staging) {
    const auto path = staging / "index" / "index_manifest.json";
    std::ifstream input(path);
    auto manifest = nlohmann::json::parse(input);
    input.close();
    manifest["created_from"]["binary_blocks_manifest_blake3"] = "blake3:" + std::string(64, '0');
    std::ofstream(path, std::ios::trunc) << manifest.dump(2);
  };
  require(has_manifest_digest_finding(build_and_validate(
              "manifest-digest-replaced",
              {.rows = complete_rows(), .edit_after_index = replace_digest})),
          "a recorded digest that is not the recomputed one is reported");

  require(has_manifest_digest_finding(build_and_validate(
              "manifest-digest-record",
              {.rows = complete_rows(),
               .edit_after_index = edit_first_record([](nlohmann::json& record) {
                 record["block_length"] = record["block_length"].get<std::uint64_t>() + 1;
               })})),
          "a block index record changed after the index was written is reported");

  require(has_manifest_digest_finding(build_and_validate(
              "manifest-digest-unrecomputable",
              {.rows = complete_rows(),
               .edit_after_index = edit_first_record([](nlohmann::json& record) {
                 record.erase("payload_blake3");
               })})),
          "a block index record the manifest cannot be built from is reported");
}

void test_unreadable_index_compares_only_chunk_rows() {
  const auto write_chunk = [](const std::filesystem::path& staging) {
    write_jsonl(staging / svp::package::kTranscriptChunksPath,
                {{{"id", "chunk_000001_000002"}, {"start_us", 0}, {"end_us", kTextRegionEndUs}}});
  };
  const auto corrupt_index = [](const std::filesystem::path& staging) {
    std::ofstream(staging / svp::package::kEmbeddingIndexPath, std::ios::trunc) << "{not json\n";
  };

  const auto unreadable = embedding_findings(build_and_validate(
      "index-unreadable",
      {.rows = complete_rows(), .edit_staging = write_chunk, .edit_after_index = corrupt_index}));
  require(has_code(unreadable, kCodeEmbeddingRecordInvalid), "the unreadable index is reported");
  require(!has_code(unreadable, kCodeEmbeddingIndexMismatch),
          "embedding index rows are not compared without readable records");

  const auto chunk_changed = embedding_findings(build_and_validate(
      "index-unreadable-chunk",
      {.rows = complete_rows(),
       .edit_staging = write_chunk,
       .edit_index =
           [](sqlite3& database) {
             execute(database, "UPDATE objects SET end_us = end_us + 1 "
                               "WHERE object_type = 'transcript_chunk'");
           },
       .edit_after_index = corrupt_index}));
  require(has_finding(chunk_changed, kCodeEmbeddingIndexMismatch, kSqlitePath + "objects"),
          "transcript chunk rows are still compared");
}

}  // namespace

int main() {
  try {
    test_written_index_matches_its_records();
    test_index_rows_differing_from_records_mismatch();
    test_repeated_index_rows_mismatch();
    test_rows_of_an_id_under_another_type_mismatch();
    test_row_id_that_is_not_utf8_is_reported();
    test_vector_differing_from_its_block_mismatches();
    test_only_vec0_vector_storage_tables_are_excluded();
    test_block_manifest_digest_is_recomputed();
    test_unreadable_index_compares_only_chunk_rows();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
