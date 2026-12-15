#pragma once

// The shared embedding checks of RC2 §16.2 and §23.6 for SVPI sidecars. A
// sidecar is semantic when an observation section holds a file, whatever its
// manifest says about that section; a core-only sidecar has at most an empty
// directory for each and no embeddings to check. A semantic sidecar gets the
// checks a full package gets: the embedding block stream traversal, the
// records, references and required coverage (add_embedding_findings), the
// required index tables, and the SQLite consistency of embedding rows
// (add_embedding_index_findings). The SVPI structure checks own the rest of
// the sidecar.

#include "embedding_source_layers.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

// True when a section of the package layout other than media, index and
// provenance, which every sidecar fills, holds a file.
[[nodiscard]] bool is_semantic_svpi(const svp::package::PackageLayout& layout);

// Runs the embedding checks on a semantic sidecar. `sidecar` is its own ZIP
// file (embedded_sidecar_copy.hpp) and `layers` reads it. Throws when the
// registries or schemas under `registry_root` and `schema_root` cannot be
// read; package content never throws.
void add_svpi_embedding_findings(ValidationReport& report,
                                 const ValidationCodeRegistry& registry,
                                 const std::filesystem::path& sidecar,
                                 const svp::package::PackageLayout& layout,
                                 EmbeddingSourceLayers& layers,
                                 const std::filesystem::path& registry_root,
                                 const std::filesystem::path& schema_root);

}  // namespace svp::validation
