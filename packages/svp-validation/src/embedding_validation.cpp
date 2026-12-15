#include "embedding_validation.hpp"

#include "embedding_category_validations.hpp"
#include "embedding_coverage_record.hpp"
#include "embedding_coverage_validation.hpp"
#include "embedding_model_provenance.hpp"
#include "embedding_processor_records.hpp"
#include "embedding_record_validation.hpp"
#include "embedding_reference_validation.hpp"
#include "embedding_set_contracts.hpp"
#include "embedding_unreferenced_blocks.hpp"
#include "json_record_fields.hpp"

#include <exception>
#include <set>
#include <string>

namespace svp::validation {

EmbeddingRecordSet add_embedding_findings(ValidationReport& report,
                                          const ValidationCodeRegistry& registry,
                                          const std::filesystem::path& package_path,
                                          const svp::package::PackageLayout& layout,
                                          const BlockStreamEvidence& blocks,
                                          EmbeddingSourceLayers& layers,
                                          const EmbeddingSchemas& schemas,
                                          const svp::models::ReferenceModelSet& reference_models) {
  EmbeddingRecordSet records;
  // Package content never makes the package unreadable: a check that cannot
  // finish is an embedding finding, and the rest of the validator still runs.
  try {
    records = read_embedding_records(report, registry, package_path, layout, schemas);
    add_embedding_record_findings(report, registry, package_path, blocks, reference_models, records);
    add_unreferenced_embedding_block_findings(report, registry, blocks, records);
    add_embedding_model_provenance_findings(report, registry, records, layers);
    add_unreadable_processor_records_finding(report, registry, layers);
    add_embedding_set_contract_findings(report, registry, records, reference_models);

    const auto coverage = read_embedding_coverage_record(report, registry, package_path, layout,
                                                         schemas.embedding_coverage);
    std::set<svp::package::EmbeddingCoverageCategory> omitted;
    for (const auto& [category, state] : coverage.states) {
      if (state == EmbeddingCategoryState::omitted_by_request) {
        omitted.insert(category);
      }
    }
    add_embedding_reference_findings(report, registry, records, layers, omitted);
    add_embedding_coverage_findings(report, registry, records, layers, coverage, schemas);
    for (const auto& validation : embedding_category_validations()) {
      if (validation.check_category != nullptr) {
        validation.check_category(EmbeddingCategoryCheck{.report = report,
                                                         .registry = registry,
                                                         .records = records,
                                                         .layers = layers,
                                                         .schemas = schemas,
                                                         .state = coverage.state(validation.category)});
      }
    }
  } catch (const std::exception& error) {
    add_finding(report, make_finding(registry, kCodeEmbeddingRecordInvalid,
                                     entry_report_path(kEmbeddingIndexEntry),
                                     std::string{"embedding checks could not finish: "} +
                                         error.what()));
  }
  return records;
}

}  // namespace svp::validation
