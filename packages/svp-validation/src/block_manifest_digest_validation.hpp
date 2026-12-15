#pragma once

// RC2 §17.6 block manifest commitment: recomputes
// `created_from.binary_blocks_manifest_blake3` of index/index_manifest.json
// from the package's committed block index records, independently of
// index/index.sqlite, and reports a mismatch as
// ERR_CORE_INDEX_MANIFEST_INVALID.

#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>

namespace svp::validation {

void add_block_manifest_digest_findings(ValidationReport& report,
                                        const ValidationCodeRegistry& registry,
                                        const std::filesystem::path& package_path,
                                        const svp::package::PackageLayout& layout,
                                        const nlohmann::json& index_manifest);

}  // namespace svp::validation
