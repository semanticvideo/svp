#pragma once

// The source records a coverage category requires one vector for (RC2
// §16.2.3), read from finalized staging. Each source is named by the ID its
// embedding record is built from (svp::vision::ProducedEmbedding::source_id).
// Each category's producer unit (embedding_categories/) owns its enumerator;
// this file dispatches to it and holds the record reading the units share.
//
// A missing file is an empty source set. A record that is not a JSON object
// or lacks its ID is malformed input, never a source to skip.

#include "svp/package/embedding_coverage_category.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder {

class EmbeddingSourceRecordError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The required source IDs in source file order. Throws
// EmbeddingSourceRecordError for a malformed record and std::logic_error for a
// category this builder has no enumerator for.
[[nodiscard]] std::vector<std::string> required_embedding_sources(
    svp::package::EmbeddingCoverageCategory category, const std::filesystem::path& staging_dir);

// Every record of staging_dir/relative_path, in file order. Throws
// EmbeddingSourceRecordError for a line that is not a record.
[[nodiscard]] std::vector<nlohmann::json> read_embedding_source_records(
    const std::filesystem::path& staging_dir, std::string_view relative_path);

// The ID `select` returns for each record of staging_dir/relative_path, in
// file order; `select` returns nullopt for a record that needs no vector and
// an empty ID for a record without one. Throws EmbeddingSourceRecordError for
// a line that is not a record with an ID.
[[nodiscard]] std::vector<std::string> collect_embedding_source_ids(
    const std::filesystem::path& staging_dir, std::string_view relative_path,
    const std::function<std::optional<std::string>(const nlohmann::json&)>& select);

// The record's string field `key`, or an empty string.
[[nodiscard]] std::string embedding_source_string_field(const nlohmann::json& record,
                                                        const char* key);

}  // namespace svp::builder
