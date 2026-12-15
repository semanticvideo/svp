#pragma once

// The shared embedding checks of RC2 §16.2 and §23.6 for SVPI sidecars. A
// sidecar is semantic when a section its manifest declares holds a file; a
// core-only sidecar declares every section with at most an empty directory
// and has no embeddings to check. A semantic sidecar gets the checks a full
// package gets: the embedding block stream traversal, the records,
// references and required coverage (add_embedding_findings) and the SQLite
// consistency of embedding rows (add_embedding_index_findings). Only
// embedding findings are reported; the SVPI structure checks own the rest
// of the sidecar.

#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

// True when a section the sidecar's manifest declares holds a file.
[[nodiscard]] bool is_semantic_svpi(const std::filesystem::path& package_path,
                                    const svp::package::PackageLayout& layout);

// Runs the embedding checks on a semantic sidecar. `package_path` is the
// sidecar or the ISO BMFF container that embeds it. Throws when the
// registries or schemas under `registry_root` and `schema_root` cannot be
// read; package content never throws.
void add_svpi_embedding_findings(ValidationReport& report,
                                 const ValidationCodeRegistry& registry,
                                 const std::filesystem::path& package_path,
                                 const svp::package::PackageLayout& layout,
                                 const std::filesystem::path& registry_root,
                                 const std::filesystem::path& schema_root);

}  // namespace svp::validation
