#include "embedding_unreferenced_blocks.hpp"

#include "embedding_finding_aggregator.hpp"
#include "json_record_fields.hpp"

#include <cstdint>
#include <set>
#include <string>
#include <string_view>

namespace svp::validation {
namespace {

constexpr std::string_view kEmbeddingBlocksEntry = "embeddings/embeddings.blocks.svpez";

}  // namespace

void add_unreferenced_embedding_block_findings(ValidationReport& report,
                                               const ValidationCodeRegistry& registry,
                                               const EmbeddingBlockEvidence& blocks,
                                               const EmbeddingRecordSet& records) {
  if (!blocks.traversed || !records.rows_readable) {
    return;  // Without both files the missing or unreadable one is the finding.
  }
  std::set<std::int64_t> referenced;
  for (const auto& row : records.rows) {
    if (const auto offset = json_integer_field(row.value, "block_offset")) {
      referenced.insert(*offset);
    }
  }
  EmbeddingFindingAggregator findings;
  for (const auto& [offset, location] : blocks.blocks) {
    if (location.valid && !referenced.contains(static_cast<std::int64_t>(offset))) {
      findings.add(kCodeEmbeddingRecordInvalid, entry_report_path(kEmbeddingBlocksEntry),
                   "embedding block is referenced by no embedding row",
                   "offset " + std::to_string(offset));
    }
  }
  findings.flush(report, registry);
}

}  // namespace svp::validation
