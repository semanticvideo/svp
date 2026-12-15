#include "embedding_set_contracts.hpp"

#include "embedding_finding_aggregator.hpp"
#include "json_record_fields.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

namespace svp::validation {

void add_embedding_set_contract_findings(ValidationReport& report,
                                         const ValidationCodeRegistry& registry,
                                         const EmbeddingRecordSet& records,
                                         const svp::models::ReferenceModelSet& reference_models) {
  if (!records.sets_readable) {
    return;  // The unreadable sets file is the primary finding.
  }
  EmbeddingFindingAggregator findings;
  const auto path = entry_report_path(kEmbeddingSetsEntry);
  for (const auto& [set_id, set] : records.sets) {
    if (set.preprocessing_id.empty()) {
      continue;  // The set schema reports the missing field.
    }
    const auto model = std::find_if(
        reference_models.models.begin(), reference_models.models.end(),
        [&](const svp::models::ReferenceModel& candidate) {
          return candidate.model_id == set.model_id;
        });
    if (model == reference_models.models.end()) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "set's model_id is not a model of the reference model set", set_id);
      continue;
    }
    const auto contract = std::find_if(
        model->embedding_contracts.begin(), model->embedding_contracts.end(),
        [&](const svp::models::EmbeddingContract& candidate) {
          return candidate.preprocessing_id == set.preprocessing_id;
        });
    if (contract == model->embedding_contracts.end()) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "set's preprocessing_id names no embedding contract of its model", set_id);
      continue;
    }
    if (set.dimension != static_cast<std::int64_t>(contract->output.dimension) ||
        set.dtype != contract->output.dtype ||
        set.normalization != contract->output.normalization) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "set's dimension, dtype or normalization differs from its contract's output",
                   set_id);
    }
  }
  findings.flush(report, registry);
}

}  // namespace svp::validation
