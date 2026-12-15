#pragma once

// The optional face appearance layer (RC2 §13.5, §18.4, §23.7) of a package
// or a sidecar: its record, its files, and the entities, tracks and processor
// record it declares. Without provenance/face_capture.json only the absence
// of all of those is checked.

#include "embedding_source_layers.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

// `layers` reads the package `layout` describes. Its path is a ZIP file of its
// own: face snapshots inside an ISO BMFF container cannot be read. Throws std::runtime_error when a face schema under `schema_root` cannot be read;
// package content never throws.
void add_face_layer_findings(ValidationReport& report, const ValidationCodeRegistry& registry,
                             const svp::package::PackageLayout& layout,
                             EmbeddingSourceLayers& layers,
                             const std::filesystem::path& schema_root);

}  // namespace svp::validation
