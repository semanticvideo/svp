#pragma once

// Embedding references in both directions (RC2 §16.2.3 rule 6, §23.6 rule 5):
// every row's input_ref resolves to a record of the layer its kind names,
// with the expected time and evidence locators, and is referenced back by
// its owner where the kind has an owning reference; every owning reference
// present on a source record resolves to one row of the expected kind and
// source. Findings are ERR_EMBEDDING_UNRESOLVED_REFERENCE.
//
// Categories recorded as omitted by request are left to the coverage checks,
// which report their rows and references as a contradiction.

#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "svp/package/embedding_coverage_category.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <set>

namespace svp::validation {

void add_embedding_reference_findings(ValidationReport& report,
                                      const ValidationCodeRegistry& registry,
                                      const EmbeddingRecordSet& records,
                                      EmbeddingSourceLayers& layers,
                                      const std::set<svp::package::EmbeddingCoverageCategory>& omitted);

}  // namespace svp::validation
