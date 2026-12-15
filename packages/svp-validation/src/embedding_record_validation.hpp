#pragma once

// Record-level embedding checks (RC2 §16.1, §16.2.1, §23.6 rules 2 and 3):
// unique IDs, one row per (input_kind, input_ref, embedding_set_id) and per
// source and kind, row/set agreement, the block each row maps to, and its
// decoded vector. Each set's model record is checked separately
// (embedding_model_provenance.hpp). Rows on blocks the traversal already
// rejected, or never reached because of a broken block, keep that block
// finding and are not decoded. Neither is a row
// whose slot another row has, or whose vector dimension is not its set's and
// its set's contract's: its vector means nothing, and a small block could
// otherwise stand for any amount of memory. What is decoded is therefore at
// most one vector of a contract's dimension per row.
//
// References between rows and source records are checked separately
// (embedding_reference_validation.hpp).

#include "block_stream_evidence.hpp"
#include "embedding_records.hpp"
#include "svp/models/reference_model_set.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

// Fills each row's resolved block, slot and vector digest.
void add_embedding_record_findings(ValidationReport& report,
                                   const ValidationCodeRegistry& registry,
                                   const std::filesystem::path& package_path,
                                   const BlockStreamEvidence& blocks,
                                   const svp::models::ReferenceModelSet& reference_models,
                                   EmbeddingRecordSet& records);

}  // namespace svp::validation
