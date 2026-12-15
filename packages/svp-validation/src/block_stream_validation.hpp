#pragma once

#include "embedding_block_evidence.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

// Validates the depth, mask and embedding block streams and returns what the
// traversal of the embedding stream found, for the embedding record checks.
[[nodiscard]] EmbeddingBlockEvidence add_block_stream_findings(
    ValidationReport& report,
    const ValidationCodeRegistry& registry,
    const std::filesystem::path& package_path,
    const svp::package::PackageLayout& layout);

// Validates only the embedding entries and block stream: the missing-entry
// findings of the embedding sets, index and block stream, and the embedding
// stream's traversal, whose evidence it returns. add_block_stream_findings
// runs exactly this after the depth and mask streams.
[[nodiscard]] EmbeddingBlockEvidence add_embedding_block_stream_findings(
    ValidationReport& report,
    const ValidationCodeRegistry& registry,
    const std::filesystem::path& package_path,
    const svp::package::PackageLayout& layout);

}  // namespace svp::validation
