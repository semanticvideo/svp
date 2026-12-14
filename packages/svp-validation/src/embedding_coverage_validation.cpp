#include "embedding_coverage_validation.hpp"

#include "embedding_coverage_enumerators.hpp"
#include "embedding_finding_aggregator.hpp"
#include "embedding_kind_rules.hpp"
#include "json_record_fields.hpp"

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;
using svp::package::embedding_coverage_category_of;

// The records that exist only for a category's output, which an omitted
// category must not carry (RC2 §16.2.4 rule 3).
constexpr std::string_view kChunksEntry = "transcript/chunks.jsonl";
constexpr std::string_view kVoiceObservationsEntry = "transcript/speaker_voice_observations.jsonl";

std::string category_key(EmbeddingCoverageCategory category) {
  return std::string{svp::package::embedding_coverage_category_info(category).key};
}

std::string coverage_path(EmbeddingCoverageCategory category) {
  return entry_report_path(kEmbeddingIndexEntry) + "#" + category_key(category);
}

std::string record_path(EmbeddingCoverageCategory category) {
  return entry_report_path(kEmbeddingCoverageEntry) + "#/categories/" + category_key(category);
}

std::vector<const EmbeddingKindRule*> kind_rules_of(EmbeddingCoverageCategory category) {
  std::vector<const EmbeddingKindRule*> rules;
  for (const auto& rule : embedding_kind_rules()) {
    if (embedding_coverage_category_of(rule.kind) == category) {
      rules.push_back(&rule);
    }
  }
  return rules;
}

std::size_t rows_of(const EmbeddingRecordSet& records, EmbeddingCoverageCategory category) {
  std::size_t count = 0;
  for (const auto& row : records.rows) {
    if (row.kind.has_value() && embedding_coverage_category_of(*row.kind) == category) {
      ++count;
    }
  }
  return count;
}

void check_omission(ValidationReport& report,
                    const ValidationCodeRegistry& registry,
                    const EmbeddingRecordSet& records,
                    EmbeddingSourceLayers& layers,
                    EmbeddingCoverageCategory category) {
  std::vector<std::string> contradictions;
  if (const auto rows = rows_of(records, category); rows > 0) {
    contradictions.push_back(std::to_string(rows) + " embedding rows");
  }
  std::size_t references = 0;
  for (const auto* rule : kind_rules_of(category)) {
    if (rule->owner_ref_field.empty()) {
      continue;
    }
    for (const auto& record : layers.layer(rule->source_entry, rule->source_id_field).records) {
      references += json_has_field(record.value, rule->owner_ref_field) ? 1 : 0;
    }
  }
  if (references > 0) {
    contradictions.push_back(std::to_string(references) + " owning references");
  }
  const auto own_records = category == EmbeddingCoverageCategory::transcript_chunk
                               ? kChunksEntry
                               : category == EmbeddingCoverageCategory::speaker_voice
                                     ? kVoiceObservationsEntry
                                     : std::string_view{};
  if (!own_records.empty() && layers.has_entry(own_records)) {
    contradictions.push_back(std::string{own_records});
  }

  const auto key = category_key(category);
  if (contradictions.empty()) {
    add_finding(report, make_finding(registry, kCodeEmbeddingOmittedByRequest,
                                     record_path(category),
                                     "Category " + key + " was omitted by request."));
    return;
  }
  std::string message = "Category " + key + " is recorded as omitted_by_request but the package "
                         "carries its output:";
  for (const auto& contradiction : contradictions) {
    message += " " + contradiction + ";";
  }
  message.back() = '.';
  add_finding(report, make_finding(registry, kCodeEmbeddingRecordInvalid, record_path(category),
                                   std::move(message)));
}

void check_expected_sources(ValidationReport& report,
                            const ValidationCodeRegistry& registry,
                            const EmbeddingRecordSet& records,
                            EmbeddingSourceLayers& layers,
                            const EmbeddingSchemas& schemas,
                            EmbeddingCoverageCategory category,
                            EmbeddingFindingAggregator& findings) {
  const auto enumerator = embedding_coverage_enumerator(category);
  if (enumerator == nullptr) {
    return;
  }
  const auto key = category_key(category);
  EmbeddingCoverageContext context{
      .report = report, .registry = registry, .layers = layers, .schemas = schemas};
  const auto expected = enumerator(context);
  if (expected.unestablished_cause.has_value()) {
    findings.add(kCodeEmbeddingRequiredCoverageMissing, coverage_path(category),
                 "required " + key + " coverage cannot be established: " +
                     *expected.unestablished_cause,
                 "");
    return;
  }

  if (!records.rows_readable) {
    return;  // The unreadable embedding index is the primary finding (§23.6).
  }
  std::set<std::pair<EmbeddingInputKind, std::string>> present;
  for (const auto& row : records.rows) {
    if (row.kind.has_value()) {
      present.emplace(*row.kind, row.input_ref);
    }
  }
  std::set<std::pair<EmbeddingInputKind, std::string>> expected_keys;
  std::vector<std::string> missing;
  for (const auto& source : expected.sources) {
    expected_keys.emplace(source.kind, source.input_ref);
    if (!present.contains({source.kind, source.input_ref})) {
      missing.push_back(source.input_ref);
    }
  }
  if (!missing.empty()) {
    for (auto& source : missing) {
      findings.add(kCodeEmbeddingRequiredCoverageMissing, coverage_path(category),
                   "required " + key + " sources have no embedding row: " +
                       std::to_string(missing.size()) + " of " +
                       std::to_string(expected.sources.size()) + " expected are missing",
                   std::move(source));
    }
  }

  // Rows of this category whose source record exists but is not an expected
  // source; rows naming no record at all are left to reference validation.
  for (const auto& row : records.rows) {
    if (!row.kind.has_value()) {
      continue;
    }
    const auto& rule = embedding_kind_rule(*row.kind);
    if (embedding_coverage_category_of(*row.kind) != category ||
        expected_keys.contains({*row.kind, row.input_ref}) ||
        layers.layer(rule.source_entry, rule.source_id_field).find(row.input_ref) == nullptr) {
      continue;
    }
    findings.add(kCodeEmbeddingUnresolvedReference,
                 record_report_path(kEmbeddingIndexEntry, row.line),
                 "embedding row has no expected " + key + " source", row.id);
  }
}

}  // namespace

void add_embedding_coverage_findings(ValidationReport& report,
                                     const ValidationCodeRegistry& registry,
                                     const EmbeddingRecordSet& records,
                                     EmbeddingSourceLayers& layers,
                                     const EmbeddingCoverageRecord& coverage,
                                     const EmbeddingSchemas& schemas,
                                     const EmbeddingCoverageActivation& activation) {
  for (const auto& info : svp::package::embedding_coverage_categories()) {
    const auto category = info.category;
    const auto state = coverage.state(category);
    if (state == EmbeddingCategoryState::omitted_by_request) {
      check_omission(report, registry, records, layers, category);
      continue;
    }
    if (!activation.active(category)) {
      continue;
    }

    EmbeddingFindingAggregator findings;
    if (state == EmbeddingCategoryState::absent && coverage.present && coverage.valid &&
        activation.all_active()) {
      // RC2 §16.2.4 rule 6: once every producer is present, a conforming
      // record lists every category.
      findings.add(kCodeEmbeddingRequiredCoverageMissing, coverage_path(category),
                   "required " + category_key(category) +
                       " is absent from the embedding coverage record",
                   "");
    }
    check_expected_sources(report, registry, records, layers, schemas, category, findings);
    findings.flush(report, registry);
  }
}

}  // namespace svp::validation
