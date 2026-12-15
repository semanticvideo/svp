#pragma once

// The authoritative embedding records of a package: embeddings/embedding_sets.json
// and embeddings/embeddings.index.jsonl as read and schema-checked (RC2
// §23.6 rule 1), plus what record validation resolved for each row. Coverage
// and SQLite index checks compare against these rows, never against the
// SQLite manifest.

#include "svp/blocks/block_stream.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace svp::validation {

inline constexpr std::string_view kEmbeddingSetsEntry = "embeddings/embedding_sets.json";
inline constexpr std::string_view kEmbeddingIndexEntry = "embeddings/embeddings.index.jsonl";

// The schemas embedding validation applies (RC2 §23.6 rule 1).
struct EmbeddingSchemas {
  nlohmann::json embedding_set;
  nlohmann::json embedding_index_record;
  nlohmann::json embedding_coverage;
  nlohmann::json transcript_chunk_record;
  // Where the schemas were loaded from, for a category unit's own schemas
  // (embedding_category_validation.hpp).
  std::filesystem::path schema_root;
};

// Loads the embedding schemas from `schema_root`, for the full package and
// SVPI validators alike. Throws std::runtime_error when a schema cannot be
// opened and nlohmann::json::exception when one does not parse.
[[nodiscard]] EmbeddingSchemas load_embedding_schemas(const std::filesystem::path& schema_root);

struct EmbeddingSetRecord {
  std::string id;
  std::string modality;
  std::string model_id;
  std::string model_bundle_id;
  std::string model_blake3;
  // The embedding artifact inside the bundle.
  std::string model_file_blake3;
  std::string normalization;
  std::optional<std::int64_t> dimension;
  std::string dtype;
  // Empty when absent; the set schema requires it.
  std::string preprocessing_id;
};

struct EmbeddingRowRecord {
  std::size_t line = 0;
  // The row as read, for fields only some kinds carry.
  nlohmann::json value;
  std::string id;
  std::string set_id;
  std::string input_ref;
  std::string input_kind_name;
  // nullopt when input_kind is not a known kind.
  std::optional<svp::package::EmbeddingInputKind> kind;
  std::optional<std::int64_t> start_us;
  std::optional<std::int64_t> end_us;
  std::optional<std::int64_t> sample_time_us;

  // Set by record validation: the valid block the row resolves to; the slot
  // of its vector in that block, always below the block's extent_0 and the one
  // resolution of vector_index every later check uses; and the BLAKE3 of its
  // vector's little-endian float32 bytes once the vector decoded and passed
  // the vector check. Only a row with a slot has its vector decoded, so a slot
  // belongs to one row, and a row whose vector cannot be what its set declares
  // has none.
  std::optional<svp::blocks::BlockHeaderV1> block;
  std::optional<std::uint32_t> slot;
  std::optional<std::array<std::uint8_t, 32>> vector_digest;
};

struct EmbeddingRecordSet {
  bool sets_readable = false;
  bool rows_readable = false;
  std::map<std::string, EmbeddingSetRecord, std::less<>> sets;
  std::vector<EmbeddingRowRecord> rows;

  [[nodiscard]] const EmbeddingSetRecord* find_set(std::string_view id) const;
};

// The times a row is indexed under (RC2 §17.2 item 1): the interval of an
// interval kind, or sample_time_us for both ends of a point kind. nullopt
// when the row's kind is unknown or its time fields are missing.
struct EmbeddingIndexTime {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

[[nodiscard]] std::optional<EmbeddingIndexTime> embedding_index_time(const EmbeddingRowRecord& row);

// Reads both files and reports schema violations as
// ERR_EMBEDDING_RECORD_INVALID. Missing files are reported by the block
// stream checks and leave the matching part unreadable.
[[nodiscard]] EmbeddingRecordSet read_embedding_records(
    ValidationReport& report,
    const ValidationCodeRegistry& registry,
    const std::filesystem::path& package_path,
    const svp::package::PackageLayout& layout,
    const EmbeddingSchemas& schemas);

}  // namespace svp::validation
