#pragma once

// RC2 §16.1 rule 3 and §23.6 rule 2: each embedding set's preprocessing_id
// names an embedding contract of the set's model in the reference model set
// (spec/registries/reference-model-set.json, parsed by svp-models), and the
// set's dimension, dtype and normalization equal that contract's output.
// Which contract each input kind uses is checked per row
// (embedding_record_validation, from embedding_kind_rules).
//
// Findings are ERR_EMBEDDING_RECORD_INVALID: §23.6 assigns inconsistent set
// and model fields to that code.

#include "embedding_records.hpp"
#include "svp/models/reference_model_set.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

namespace svp::validation {

void add_embedding_set_contract_findings(ValidationReport& report,
                                         const ValidationCodeRegistry& registry,
                                         const EmbeddingRecordSet& records,
                                         const svp::models::ReferenceModelSet& reference_models);

}  // namespace svp::validation
