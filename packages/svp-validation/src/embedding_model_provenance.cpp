#include "embedding_model_provenance.hpp"

#include "embedding_finding_aggregator.hpp"
#include "json_record_fields.hpp"

#include <string>
#include <string_view>

namespace svp::validation {
namespace {

constexpr std::string_view kModelHashesEntry = "provenance/model_hashes.jsonl";
// Provenance digests may carry this prefix; embedding digests never do, and
// the two compare by hexadecimal value (RC2 §16.2.1 item 4).
constexpr std::string_view kBlake3DigestPrefix = "blake3:";

std::string_view without_digest_prefix(std::string_view digest) {
  return digest.starts_with(kBlake3DigestPrefix) ? digest.substr(kBlake3DigestPrefix.size())
                                                 : digest;
}

}  // namespace

void add_embedding_model_provenance_findings(ValidationReport& report,
                                             const ValidationCodeRegistry& registry,
                                             const EmbeddingRecordSet& records,
                                             EmbeddingSourceLayers& layers) {
  if (!records.sets_readable) {
    return;  // The unreadable sets file is the primary finding.
  }
  EmbeddingFindingAggregator findings;
  const auto path = entry_report_path(kEmbeddingSetsEntry);
  const auto& model_hashes = layers.layer(kModelHashesEntry, "model_bundle_id");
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
    const auto model_id = json_string_field(record->value, "id");
    const auto bundle_blake3 = json_string_field(record->value, "bundle_blake3");
    if (model_id != set.model_id || !bundle_blake3.has_value() ||
        without_digest_prefix(*bundle_blake3) != set.model_blake3) {
      findings.add(kCodeEmbeddingRecordInvalid, path,
                   "set's model_id or model_blake3 differs from its record in "
                   "provenance/model_hashes.jsonl",
                   set_id);
    }
  }
  findings.flush(report, registry);
}

}  // namespace svp::validation
