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

#include <cstdint>

namespace svp::validation {

// Whether a vector of `dimension` values can be what a row of `set` claims:
// the dimension is the set's own and the output of the contract the set names.
// When `set` is nullptr or names no known contract, which other checks report,
// it must be the output of some contract, so such rows are still diagnosed.
// Only these vectors are decoded, so the reference model set bounds what one
// row can cost whatever a package declares.
[[nodiscard]] bool embedding_vector_dimension_is_plausible(
    const EmbeddingSetRecord* set, std::uint32_t dimension,
    const svp::models::ReferenceModelSet& reference_models);

void add_embedding_set_contract_findings(ValidationReport& report,
                                         const ValidationCodeRegistry& registry,
                                         const EmbeddingRecordSet& records,
                                         const svp::models::ReferenceModelSet& reference_models);

}  // namespace svp::validation
