#include "embedding_reference_validation.hpp"

#include "embedding_category_validations.hpp"
#include "embedding_finding_aggregator.hpp"
#include "embedding_kind_rules.hpp"
#include "json_record_fields.hpp"

#include <map>
#include <string>
#include <utility>

namespace svp::validation {
namespace {

using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;
using svp::package::embedding_coverage_category_of;

void check_row_to_source(const EmbeddingRowRecord& row,
                         EmbeddingSourceLayers& layers,
                         const EmbeddingRowReference& reference) {
  const auto& rule = embedding_kind_rule(*row.kind);
  const auto& layer = layers.layer(rule.source_entry, rule.source_id_field);
  const auto* source = layer.find(row.input_ref);
  if (source == nullptr) {
    reference.unresolved(*row.kind == EmbeddingInputKind::text_observation
                             ? "text_observation input_ref names no text region"
                             : "input_ref names no record of its input kind's layer");
    return;
  }

  // The category's own row check (embedding_category_validations.hpp).
  const auto& validation = embedding_category_validation(embedding_coverage_category_of(*row.kind));
  if (validation.check_row != nullptr) {
    validation.check_row(EmbeddingRowCheck{
        .row = row, .source = source->value, .layers = layers, .reference = reference});
  }

  if (!rule.owner_ref_field.empty() &&
      json_string_field(source->value, rule.owner_ref_field) != row.id) {
    reference.unresolved("source record does not reference this row through its owning field");
  }
}

void check_owner_references(const EmbeddingRecordSet& records,
                            EmbeddingSourceLayers& layers,
                            const std::set<EmbeddingCoverageCategory>& omitted,
                            EmbeddingFindingAggregator& findings) {
  std::map<std::string, const EmbeddingRowRecord*, std::less<>> row_by_id;
  for (const auto& row : records.rows) {
    row_by_id.emplace(row.id, &row);
  }

  std::map<std::string, std::size_t> claims;
  for (const auto& rule : embedding_kind_rules()) {
    if (rule.owner_ref_field.empty() || omitted.contains(embedding_coverage_category_of(rule.kind))) {
      continue;
    }
    const auto& layer = layers.layer(rule.source_entry, rule.source_id_field);
    for (const auto& record : layer.records) {
      const auto ref = json_string_field(record.value, rule.owner_ref_field);
      if (!ref.has_value()) {
        continue;
      }
      const auto path = record_report_path(rule.source_entry, record.line);
      const auto owner = json_string_field(record.value, rule.source_id_field).value_or("");
      const auto add = [&](std::string cause) {
        findings.add(kCodeEmbeddingUnresolvedReference, path, std::move(cause),
                     owner.empty() ? *ref : owner);
      };
      if (++claims[*ref] == 2) {
        add("embedding row is claimed by more than one owning reference");
      }
      const auto found = row_by_id.find(*ref);
      if (found == row_by_id.end()) {
        if (records.rows_readable) {
          add("owning reference names no embedding row");
        }
        continue;
      }
      const auto& row = *found->second;
      if (row.kind != rule.kind) {
        add("owning reference names a row of another input kind");
      } else if (row.input_ref != owner) {
        add("owning reference names a row that embeds another source");
      }
    }
  }
}

}  // namespace

void add_embedding_reference_findings(ValidationReport& report,
                                      const ValidationCodeRegistry& registry,
                                      const EmbeddingRecordSet& records,
                                      EmbeddingSourceLayers& layers,
                                      const std::set<EmbeddingCoverageCategory>& omitted) {
  EmbeddingFindingAggregator findings;
  for (const auto& row : records.rows) {
    if (!row.kind.has_value() || omitted.contains(embedding_coverage_category_of(*row.kind))) {
      continue;
    }
    check_row_to_source(row, layers, EmbeddingRowReference{findings, row});
  }
  check_owner_references(records, layers, omitted, findings);
  findings.flush(report, registry);
}

}  // namespace svp::validation
