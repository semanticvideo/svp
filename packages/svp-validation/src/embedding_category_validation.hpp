#pragma once

// One coverage category's validation unit (RC2 §16.2.3, §23.6 rules 4 and 5):
// its expected-source enumerator, the check of each of its rows against the
// source record the row resolves to, and its whole-category checks. Each unit
// lives in its own file and is registered once in the fixed list of
// embedding_category_validations.cpp, which names every category.

#include "embedding_coverage_enumerators.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_finding_aggregator.hpp"
#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "json_record_fields.hpp"
#include "svp/package/embedding_coverage_category.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <utility>

namespace svp::validation {

// Reports ERR_EMBEDDING_UNRESOLVED_REFERENCE findings about one row.
class EmbeddingRowReference {
 public:
  EmbeddingRowReference(EmbeddingFindingAggregator& findings, const EmbeddingRowRecord& row)
      : findings_(findings),
        path_(record_report_path(kEmbeddingIndexEntry, row.line)),
        subject_(row.id.empty() ? "line " + std::to_string(row.line) : row.id) {}

  void unresolved(std::string cause) const {
    findings_.add(kCodeEmbeddingUnresolvedReference, path_, std::move(cause), subject_);
  }

 private:
  EmbeddingFindingAggregator& findings_;
  std::string path_;
  std::string subject_;
};

// The row's interval equals the source record's start_us and end_us.
[[nodiscard]] inline bool same_embedding_interval(const EmbeddingRowRecord& row,
                                                  const nlohmann::json& source) {
  return row.start_us.has_value() && row.end_us.has_value() &&
         json_integer_field(source, "start_us") == row.start_us &&
         json_integer_field(source, "end_us") == row.end_us;
}

// One row of the category, the source record its input_ref resolves to, and
// where its findings go. The owning reference back to the row is checked by
// the shared reference validation.
struct EmbeddingRowCheck {
  const EmbeddingRowRecord& row;
  const nlohmann::json& source;
  EmbeddingSourceLayers& layers;
  const EmbeddingRowReference& reference;
};

// The whole category, once per package, whatever its coverage state.
struct EmbeddingCategoryCheck {
  ValidationReport& report;
  const ValidationCodeRegistry& registry;
  const EmbeddingRecordSet& records;
  EmbeddingSourceLayers& layers;
  const EmbeddingSchemas& schemas;
  EmbeddingCategoryState state;
};

struct EmbeddingCategoryValidation {
  svp::package::EmbeddingCoverageCategory category;
  // The category's expected sources; nullptr while it enumerates none.
  EmbeddingCoverageEnumerator enumerator = nullptr;
  // Checks one row of the category against its source record; nullptr when
  // the category has no row check beyond the shared ones.
  void (*check_row)(const EmbeddingRowCheck& check) = nullptr;
  // Checks the category as a whole; nullptr when it has none.
  void (*check_category)(const EmbeddingCategoryCheck& check) = nullptr;
  // A package entry that exists only for the category's output, which a
  // category omitted by request must not carry; empty when it has none.
  std::string_view own_records_entry;
};

}  // namespace svp::validation
