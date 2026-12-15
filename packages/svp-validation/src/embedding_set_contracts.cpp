#include "embedding_set_contracts.hpp"

#include "embedding_finding_aggregator.hpp"
#include "json_record_fields.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

namespace svp::validation {
namespace {

const svp::models::ReferenceModel* model_of(const EmbeddingSetRecord& set,
                                            const svp::models::ReferenceModelSet& models) {
  const auto found =
      std::find_if(models.models.begin(), models.models.end(),
                   [&](const auto& candidate) { return candidate.model_id == set.model_id; });
  return found == models.models.end() ? nullptr : &*found;
}

const svp::models::EmbeddingContract* contract_of(const EmbeddingSetRecord& set,
                                                  const svp::models::ReferenceModel& model) {
  const auto found = std::find_if(
      model.embedding_contracts.begin(), model.embedding_contracts.end(),
      [&](const auto& candidate) { return candidate.preprocessing_id == set.preprocessing_id; });
  return found == model.embedding_contracts.end() ? nullptr : &*found;
}

}  // namespace

bool embedding_vector_dimension_is_plausible(
    const EmbeddingSetRecord* set, std::uint32_t dimension,
    const svp::models::ReferenceModelSet& reference_models) {
  if (set != nullptr) {
    if (set->dimension != static_cast<std::int64_t>(dimension)) {
      return false;
    }
    const auto* model = model_of(*set, reference_models);
    const auto* contract = model == nullptr ? nullptr : contract_of(*set, *model);
    if (contract != nullptr) {
      return contract->output.dimension == dimension;
    }
  }
  return std::any_of(
      reference_models.models.begin(), reference_models.models.end(), [&](const auto& model) {
        return std::any_of(
            model.embedding_contracts.begin(), model.embedding_contracts.end(),
            [&](const auto& contract) { return contract.output.dimension == dimension; });
      });
}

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
    const auto* model = model_of(set, reference_models);
    if (model == nullptr) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "set's model_id is not a model of the reference model set", set_id);
      continue;
    }
    const auto* contract = contract_of(set, *model);
    if (contract == nullptr) {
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
