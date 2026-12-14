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

}  // namespace svp::validation
