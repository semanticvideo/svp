#include "spatial_block_record_validation.hpp"

#include "embedding_finding_aggregator.hpp"
#include "json_record_fields.hpp"
#include "record_file_reader.hpp"
#include "svp/package/block_index_record.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>

namespace svp::validation {
namespace {

// What is wrong with the record; nullopt when nothing is, or when its block
// was already rejected or lies where a broken block ended the traversal.
std::optional<std::string> record_defect(const nlohmann::json& record,
                                         std::string_view blocks_entry,
                                         const BlockStreamEvidence& blocks) {
  if (json_string_field(record, "block_file") != blocks_entry) {
    return "block index record's block_file is not its layer's block stream";
  }
  const auto offset = json_integer_field(record, "block_offset");
  constexpr auto kNoBlock = "block index record's block_offset names no block of its block stream";
  if (!offset.has_value() || *offset < 0) {
    return kNoBlock;
  }
  const auto found = blocks.blocks.find(static_cast<std::uint64_t>(*offset));
  if (found == blocks.blocks.end()) {
    return blocks.settles(static_cast<std::uint64_t>(*offset)) ? std::optional<std::string>{kNoBlock}
                                                               : std::nullopt;
  }
  if (!found->second.valid) {
    return std::nullopt;
  }
  const auto agreement = svp::package::compare_block_record(record, found->second.header);
  if (!agreement.locators) {
    return "block index record's block locator or sizes differ from the referenced block header";
  }
  if (!agreement.digests) {
    return "block index record's payload_blake3 or block_blake3 differs from the referenced block "
           "header";
  }
  return std::nullopt;
}

}  // namespace

void add_spatial_block_record_findings(ValidationReport& report,
                                       const ValidationCodeRegistry& registry,
                                       const std::filesystem::path& package_path,
                                       const svp::package::PackageLayout& layout,
                                       std::string_view index_entry,
                                       std::string_view blocks_entry,
                                       const BlockStreamEvidence& blocks) {
  if (!layout.has_entry(std::string{index_entry})) {
    return;
  }
  const auto result = read_json_lines_from_package(package_path, std::string{index_entry});
  if (!result.has_value()) {
    return;
  }
  EmbeddingFindingAggregator findings;
  for (const auto& record : result.records) {
    if (auto defect = record_defect(record.value, blocks_entry, blocks)) {
      findings.add(kCodeIndexManifestInvalid, record_report_path(index_entry, record.line),
                   std::move(*defect),
                   json_string_field(record.value, "id")
                       .value_or("line " + std::to_string(record.line)));
    }
  }
  findings.flush(report, registry);
}

}  // namespace svp::validation
