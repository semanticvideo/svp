#include "block_stream_validation.hpp"

#include "spatial_block_record_validation.hpp"
#include "svp/blocks/block_stream.hpp"
#include "svp/package/package_layout.hpp"
#include "zip_entry_reader.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace svp::validation {
namespace {

constexpr std::string_view kManifestEntry = "manifest.json";
constexpr std::string_view kDepthIndexEntry = "spatial/depth.index.jsonl";
constexpr std::string_view kDepthBlocksEntry = "spatial/depth.blocks.svpdz";
constexpr std::string_view kMaskIndexEntry = "spatial/masks.index.jsonl";
constexpr std::string_view kMaskBlocksEntry = "spatial/masks.blocks.svpmz";
constexpr std::string_view kEmbeddingSetsEntry = "embeddings/embedding_sets.json";
constexpr std::string_view kEmbeddingIndexEntry = "embeddings/embeddings.index.jsonl";
constexpr std::string_view kEmbeddingBlocksEntry = "embeddings/embeddings.blocks.svpez";

std::string package_entry_path(std::string_view entry) {
  return "/" + std::string{entry};
}

std::optional<svp::blocks::RasterExtent> read_manifest_raster(
    const std::filesystem::path& package_path,
    const svp::package::PackageLayout& layout) {
  if (!layout.has_entry(std::string{kManifestEntry})) {
    return std::nullopt;
  }

  const auto manifest_result =
      svp::package::read_package_entry(package_path, std::string{kManifestEntry});
  if (!manifest_result.has_value()) {
    return std::nullopt;
  }

  try {
    const auto manifest = nlohmann::json::parse(manifest_result.value());
    const auto& raster = manifest.at("canonical_analysis_raster");
    const auto width = raster.at("width").get<std::uint32_t>();
    const auto height = raster.at("height").get<std::uint32_t>();
    if (width == 0 || height == 0) {
      return std::nullopt;
    }
    return svp::blocks::RasterExtent{.width = width, .height = height};
  } catch (const nlohmann::json::exception&) {
    return std::nullopt;
  }
}

void add_missing_required_entry(ValidationReport& report,
                                const ValidationCodeRegistry& registry,
                                std::string_view code,
                                std::string_view entry) {
  add_finding(report, make_finding(registry, code, package_entry_path(entry),
                                   "Required SVPB package entry is absent."));
}

std::string_view code_for_issue(svp::blocks::IssueKind issue) noexcept {
  switch (issue) {
    case svp::blocks::IssueKind::invalid_header:
      return kCodeInvalidBlockHeader;
    case svp::blocks::IssueKind::invalid_hash:
      return kCodeInvalidBlockHash;
    case svp::blocks::IssueKind::decompression_failed:
      return kTempCodeBlockPayloadDecodeFailed;
    case svp::blocks::IssueKind::forbidden_block_type:
      return kCodeForbiddenBlockType;
    case svp::blocks::IssueKind::raster_extent_mismatch:
      return kCodeRasterExtentMismatch;
  }

  return kCodeInvalidBlockHeader;
}

void add_parser_findings(ValidationReport& report,
                         const ValidationCodeRegistry& registry,
                         std::string_view entry,
                         const svp::blocks::ParseResult& result) {
  for (const auto& issue : result.issues) {
    add_finding(report, make_finding(registry, code_for_issue(issue.kind),
                                     package_entry_path(entry) + "@" +
                                         std::to_string(issue.offset),
                                     issue.message));
  }
}

// A block is valid when the traversal raised no issue at its header or at
// its payload; issues name the offset of the part they concern.
BlockStreamEvidence block_evidence_of(const svp::blocks::ParseResult& result) {
  std::set<std::uint64_t> issue_offsets;
  for (const auto& issue : result.issues) {
    issue_offsets.insert(issue.offset);
  }
  BlockStreamEvidence evidence;
  evidence.traversed = true;
  evidence.sequence_lost_at = result.sequence_lost_at;
  for (const auto& header : result.blocks) {
    const bool valid = !issue_offsets.contains(header.offset) &&
                       !issue_offsets.contains(header.offset + svp::blocks::kBlockHeaderSize);
    evidence.blocks.emplace(header.offset, BlockLocation{.header = header, .valid = valid});
  }
  return evidence;
}

std::optional<svp::blocks::ParseResult> validate_block_stream_entry(
    ValidationReport& report,
    const ValidationCodeRegistry& registry,
    const std::filesystem::path& package_path,
    std::string_view entry,
    const svp::blocks::ParseOptions& options) {
  try {
    ZipEntryReader reader{package_path, entry};
    if (!reader.is_stored()) {
      add_finding(report,
                  make_finding(registry, kTempCodeBlockEntryNotStored,
                               package_entry_path(entry),
                               "SVPB block stream package entries must use ZIP STORE."));
    }

    const auto result = svp::blocks::parse_block_stream(
        reader.size(), options,
        [&](std::byte* output, std::size_t byte_count, std::string& error_message) {
          return reader.read_exact(output, byte_count, error_message);
        });
    add_parser_findings(report, registry, entry, result);
    return result;
  } catch (const std::exception& error) {
    add_finding(report, make_finding(registry, kCodeInvalidBlockHeader,
                                     package_entry_path(entry), error.what()));
  }
  return std::nullopt;
}

}  // namespace

BlockStreamEvidence add_block_stream_findings(ValidationReport& report,
                                                 const ValidationCodeRegistry& registry,
                                                 const std::filesystem::path& package_path,
                                                 const svp::package::PackageLayout& layout) {
  const auto raster = read_manifest_raster(package_path, layout);

  if (!layout.has_entry(std::string{kDepthIndexEntry})) {
    add_missing_required_entry(report, registry, kCodeMissingDepth, kDepthIndexEntry);
  }
  if (!layout.has_entry(std::string{kDepthBlocksEntry})) {
    add_missing_required_entry(report, registry, kCodeMissingDepth, kDepthBlocksEntry);
  } else {
    svp::blocks::ParseOptions options;
    options.required_block_type = svp::blocks::BlockType::depth;
    options.required_raster_extent = raster;
    if (const auto result = validate_block_stream_entry(report, registry, package_path,
                                                        kDepthBlocksEntry, options)) {
      add_spatial_block_record_findings(report, registry, package_path, layout, kDepthIndexEntry,
                                        kDepthBlocksEntry, block_evidence_of(*result));
    }
  }

  if (!layout.has_entry(std::string{kMaskIndexEntry})) {
    add_missing_required_entry(report, registry, kCodeMissingMasks, kMaskIndexEntry);
  }
  if (!layout.has_entry(std::string{kMaskBlocksEntry})) {
    add_missing_required_entry(report, registry, kCodeMissingMasks, kMaskBlocksEntry);
  } else {
    svp::blocks::ParseOptions options;
    options.required_block_type = svp::blocks::BlockType::mask;
    options.required_raster_extent = raster;
    options.allow_empty = true;
    if (const auto result = validate_block_stream_entry(report, registry, package_path,
                                                        kMaskBlocksEntry, options)) {
      add_spatial_block_record_findings(report, registry, package_path, layout, kMaskIndexEntry,
                                        kMaskBlocksEntry, block_evidence_of(*result));
    }
  }

  return add_embedding_block_stream_findings(report, registry, package_path, layout);
}

BlockStreamEvidence add_embedding_block_stream_findings(
    ValidationReport& report,
    const ValidationCodeRegistry& registry,
    const std::filesystem::path& package_path,
    const svp::package::PackageLayout& layout) {
  if (!layout.has_entry(std::string{kEmbeddingSetsEntry})) {
    add_missing_required_entry(report, registry, kTempCodeMissingEmbeddingsEntry,
                               kEmbeddingSetsEntry);
  }
  if (!layout.has_entry(std::string{kEmbeddingIndexEntry})) {
    add_missing_required_entry(report, registry, kTempCodeMissingEmbeddingsEntry,
                               kEmbeddingIndexEntry);
  }
  BlockStreamEvidence embedding_blocks;
  if (!layout.has_entry(std::string{kEmbeddingBlocksEntry})) {
    add_missing_required_entry(report, registry, kTempCodeMissingEmbeddingsEntry,
                               kEmbeddingBlocksEntry);
  } else {
    // An empty stream is allowed here; whether it may be empty depends on the
    // embedding index and coverage (RC2 Section 16.2.3 rule 4), which the
    // embedding record and coverage checks own.
    svp::blocks::ParseOptions options;
    options.required_block_type = svp::blocks::BlockType::embedding;
    options.allow_empty = true;
    if (const auto result = validate_block_stream_entry(report, registry, package_path,
                                                        kEmbeddingBlocksEntry, options)) {
      embedding_blocks = block_evidence_of(*result);
    }
  }
  return embedding_blocks;
}

}  // namespace svp::validation
