#pragma once

// SQLite consistency of embedding rows (RC2 §17.2, §17.3, §23.6 rule 6):
// `objects`, `temporal_spans`, `binary_blocks` and `vector_index` rows for
// embeddings and transcript chunks against the authoritative decoded records,
// independent of the index manifest. Findings are
// ERR_EMBEDDING_INDEX_MISMATCH, grouped per table and cause.

#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <set>
#include <string>

struct sqlite3;

namespace svp::validation {

// What the index checks need from the embedding checks that ran before them.
struct EmbeddingIndexInputs {
  const EmbeddingRecordSet& records;
  EmbeddingSourceLayers& layers;
};

void add_embedding_index_findings(ValidationReport& report,
                                  const ValidationCodeRegistry& registry,
                                  sqlite3& database,
                                  const std::set<std::string>& table_names,
                                  const EmbeddingRecordSet& records,
                                  EmbeddingSourceLayers& layers);

}  // namespace svp::validation
