#pragma once

// The processor records of embedding work in provenance/processors.jsonl
// (RC2 §18.1): that the file reads, and that a record this builder's
// chunk, crop or scene processor wrote has an ID of its own (§8, §23 rule 6), identifies
// what §18.1 lists and names the models of the rows it produced.
//
// §18.1 fixes no processor ID, so only a record with the reference builder's
// own ID can be recognized (embedding_processor_ids.hpp,
// scene_embedding_provenance.hpp). A package without one has nothing to check
// here.

#include "embedding_category_validation.hpp"
#include "embedding_source_layers.hpp"
#include "svp/package/embedding_input_kind.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <span>
#include <string_view>

namespace svp::validation {

inline constexpr std::string_view kProcessorRecordsEntry = "provenance/processors.jsonl";

// Reports processor records that are present but cannot be read, once for
// every check that reads them.
void add_unreadable_processor_records_finding(ValidationReport& report,
                                              const ValidationCodeRegistry& registry,
                                              EmbeddingSourceLayers& layers);

// Checks the record `processor_id`, whose processor produced the rows of every
// kind in `kinds`, from one model or several.
void check_embedding_processor_record(const EmbeddingCategoryCheck& check,
                                      std::string_view processor_id,
                                      std::span<const svp::package::EmbeddingInputKind> kinds);

}  // namespace svp::validation
