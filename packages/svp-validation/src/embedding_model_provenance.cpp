#include "embedding_model_provenance.hpp"

#include "embedding_finding_aggregator.hpp"
#include "model_hash_records.hpp"

#include <string>

namespace svp::validation {

void add_embedding_model_provenance_findings(ValidationReport& report,
                                             const ValidationCodeRegistry& registry,
                                             const EmbeddingRecordSet& records,
                                             EmbeddingSourceLayers& layers) {
  if (!records.sets_readable) {
    return;  // The unreadable sets file is the primary finding.
  }
  EmbeddingFindingAggregator findings;
  const auto path = entry_report_path(kEmbeddingSetsEntry);
  const auto& model_hashes = model_hash_layer(layers);
  for (const auto& [set_id, set] : records.sets) {
    if (!model_hashes.present) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "set has no model record: provenance/model_hashes.jsonl is absent", set_id);
      continue;
    }
    if (!model_hashes.readable()) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "set has no model record: provenance/model_hashes.jsonl is not readable",
                   set_id);
      continue;
    }
    const auto* record = model_hashes.find(set.model_bundle_id);
    if (record == nullptr) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "set's model_bundle_id has no record in provenance/model_hashes.jsonl",
                   set_id);
      continue;
    }
    if (!model_record_matches(*record, set.model_id, set.model_blake3)) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "set's model_id or model_blake3 differs from its record in "
                   "provenance/model_hashes.jsonl",
                   set_id);
    }
  }
  findings.flush(report, registry);
}

}  // namespace svp::validation
