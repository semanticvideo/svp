#pragma once

// Required embedding coverage (RC2 §16.2.3, §16.2.4, §16.2.9, §23.6 rules 4
// and 7). One pass per category:
// - omitted_by_request: the category's rows, owning references and records
//   must be absent (ERR_EMBEDDING_RECORD_INVALID otherwise); a clean omission
//   is INFO_EMBEDDING_OMITTED_BY_REQUEST.
// - otherwise, for a category active at this delivery phase
//   (embedding_coverage_activation.hpp): every expected source has a row, or
//   the category reports ERR_EMBEDDING_REQUIRED_COVERAGE_MISSING once, with
//   expected and missing counts; a row of the category whose source exists
//   but is not expected is ERR_EMBEDDING_UNRESOLVED_REFERENCE.
// A package without a coverage record is legacy: every active category is
// expected. Each category is evaluated on its own, so a broken category never
// hides another category's gap.

#include "embedding_coverage_activation.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

namespace svp::validation {

void add_embedding_coverage_findings(
    ValidationReport& report,
    const ValidationCodeRegistry& registry,
    const EmbeddingRecordSet& records,
    EmbeddingSourceLayers& layers,
    const EmbeddingCoverageRecord& coverage,
    const EmbeddingSchemas& schemas,
    const EmbeddingCoverageActivation& activation = built_embedding_coverage_activation());

}  // namespace svp::validation
