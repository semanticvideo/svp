#pragma once

// RC2 §5.10 item 3, §16.2.1 rule 1 and §23.6 rule 2: every embedding set's
// model bundle has its model record in provenance/model_hashes.jsonl, keyed
// by model_bundle_id, whose canonical `id` equals the set's model_id and
// whose `bundle_blake3` equals the set's model_blake3 by hexadecimal value.
// Rows already equal their set's model fields (embedding_record_validation),
// so they agree with the record through their set.
//
// A missing file, a missing record and a field mismatch are all
// ERR_EMBEDDING_RECORD_INVALID: §23.6 assigns inconsistent set, row and model
// fields to that code, and none of these is an owning reference or input_ref.

#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

namespace svp::validation {

void add_embedding_model_provenance_findings(ValidationReport& report,
                                             const ValidationCodeRegistry& registry,
                                             const EmbeddingRecordSet& records,
                                             EmbeddingSourceLayers& layers);

}  // namespace svp::validation
