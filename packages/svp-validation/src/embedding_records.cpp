#include "embedding_records.hpp"

#include "embedding_finding_aggregator.hpp"
#include "json_record_fields.hpp"
#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"

#include <fstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace svp::validation {
namespace {

using svp::package::EmbeddingInputKind;

std::string row_subject(const nlohmann::json& value, std::size_t line) {
  return json_string_field(value, "id").value_or("line " + std::to_string(line));
}

void read_sets(EmbeddingRecordSet& records,
               EmbeddingFindingAggregator& findings,
               const std::filesystem::path& package_path,
               const nlohmann::json& schema) {
  const auto result = read_json_from_package(package_path, std::string{kEmbeddingSetsEntry});
  const auto path = entry_report_path(kEmbeddingSetsEntry);
  if (!result.has_value()) {
    findings.add(kCodeEmbeddingRecordInvalid, path,
                 "embedding_sets.json is not readable JSON: " + result.error_message, "");
    return;
  }
  records.sets_readable = true;
  for (const auto& issue : validate_json_schema_subset(result.value, schema)) {
    findings.add(kCodeEmbeddingRecordInvalid, path,
                 "embedding_sets.json violates embedding-set.schema.json at " + issue.path +
                     ": " + issue.message,
                 "");
  }

  const auto sets = result.value.is_object() ? result.value.find("sets") : result.value.end();
  if (!result.value.is_object() || sets == result.value.end() || !sets->is_array()) {
    return;
  }
  for (const auto& set : *sets) {
    EmbeddingSetRecord record{
        .id = json_string_field(set, "id").value_or(""),
        .modality = json_string_field(set, "modality").value_or(""),
        .model_id = json_string_field(set, "model_id").value_or(""),
        .model_bundle_id = json_string_field(set, "model_bundle_id").value_or(""),
        .model_blake3 = json_string_field(set, "model_blake3").value_or(""),
        .model_file_blake3 = json_string_field(set, "model_file_blake3").value_or(""),
        .normalization = json_string_field(set, "normalization").value_or(""),
        .dimension = json_integer_field(set, "dimension"),
        .dtype = json_string_field(set, "dtype").value_or(""),
        .preprocessing_id = json_string_field(set, "preprocessing_id").value_or(""),
    };
    if (record.id.empty()) {
      continue;
    }
    if (records.sets.contains(record.id)) {
      findings.add(kCodeEmbeddingRecordInvalid, path + "#" + record.id,
                   "embedding set ID is declared more than once", record.id);
      continue;
    }
    records.sets.emplace(record.id, std::move(record));
  }
}

void read_rows(EmbeddingRecordSet& records,
               EmbeddingFindingAggregator& findings,
               const std::filesystem::path& package_path,
               const nlohmann::json& schema) {
  auto result = read_json_lines_from_package(package_path, std::string{kEmbeddingIndexEntry});
  if (!result.has_value()) {
    findings.add(kCodeEmbeddingRecordInvalid, entry_report_path(kEmbeddingIndexEntry),
                 "embeddings.index.jsonl is not readable JSON lines: " + result.error_message,
                 "");
    return;
  }
  records.rows_readable = true;
  for (auto& line : result.records) {
    const auto subject = row_subject(line.value, line.line);
    for (const auto& issue : validate_json_schema_subset(line.value, schema)) {
      findings.add(kCodeEmbeddingRecordInvalid,
                   record_report_path(kEmbeddingIndexEntry, line.line),
                   "embedding index row violates embedding-index-record.schema.json at " +
                       issue.path + ": " + issue.message,
                   subject);
    }

    EmbeddingRowRecord row;
    row.line = line.line;
    row.id = json_string_field(line.value, "id").value_or("");
    row.set_id = json_string_field(line.value, "embedding_set_id").value_or("");
    row.input_ref = json_string_field(line.value, "input_ref").value_or("");
    row.input_kind_name = json_string_field(line.value, "input_kind").value_or("");
    row.kind = svp::package::parse_embedding_input_kind(row.input_kind_name);
    row.start_us = json_integer_field(line.value, "start_us");
    row.end_us = json_integer_field(line.value, "end_us");
    row.sample_time_us = json_integer_field(line.value, "sample_time_us");
    row.value = std::move(line.value);
    records.rows.push_back(std::move(row));
  }
}

nlohmann::json load_schema_document(const std::filesystem::path& path) {
  std::ifstream input{path};
  if (!input) {
    throw std::runtime_error("could not open JSON asset: " + path.string());
  }
  nlohmann::json document;
  input >> document;
  return document;
}

}  // namespace

EmbeddingSchemas load_embedding_schemas(const std::filesystem::path& schema_root) {
  return EmbeddingSchemas{
      .embedding_set = load_schema_document(schema_root / "embedding-set.schema.json"),
      .embedding_index_record =
          load_schema_document(schema_root / "embedding-index-record.schema.json"),
      .embedding_coverage = load_schema_document(schema_root / "embedding-coverage.schema.json"),
      .transcript_chunk_record =
          load_schema_document(schema_root / "transcript-chunk-record.schema.json"),
      .schema_root = schema_root,
  };
}

const EmbeddingSetRecord* EmbeddingRecordSet::find_set(std::string_view id) const {
  const auto found = sets.find(id);
  return found == sets.end() ? nullptr : &found->second;
}

std::optional<EmbeddingIndexTime> embedding_index_time(const EmbeddingRowRecord& row) {
  if (!row.kind.has_value()) {
    return std::nullopt;
  }
  if (svp::package::embedding_input_kind_is_point(*row.kind)) {
    if (!row.sample_time_us.has_value()) {
      return std::nullopt;
    }
    return EmbeddingIndexTime{.start_us = *row.sample_time_us, .end_us = *row.sample_time_us};
  }
  if (!row.start_us.has_value() || !row.end_us.has_value()) {
    return std::nullopt;
  }
  return EmbeddingIndexTime{.start_us = *row.start_us, .end_us = *row.end_us};
}

EmbeddingRecordSet read_embedding_records(ValidationReport& report,
                                          const ValidationCodeRegistry& registry,
                                          const std::filesystem::path& package_path,
                                          const svp::package::PackageLayout& layout,
                                          const EmbeddingSchemas& schemas) {
  EmbeddingRecordSet records;
  EmbeddingFindingAggregator findings;
  if (layout.has_entry(std::string{kEmbeddingSetsEntry})) {
    read_sets(records, findings, package_path, schemas.embedding_set);
  }
  if (layout.has_entry(std::string{kEmbeddingIndexEntry})) {
    read_rows(records, findings, package_path, schemas.embedding_index_record);
  }
  findings.flush(report, registry);
  return records;
}

}  // namespace svp::validation
