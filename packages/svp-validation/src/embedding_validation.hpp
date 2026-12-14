#pragma once

// Runs the embedding checks of RC2 §23.6 that read package files: records,
// references and required coverage. The SQLite comparison (rule 6) runs
// inside the index checks with the records this returns.

#include "embedding_block_evidence.hpp"
#include "embedding_records.hpp"
#include "embedding_source_layers.hpp"
#include "svp/models/reference_model_set.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>

namespace svp::validation {

[[nodiscard]] EmbeddingRecordSet add_embedding_findings(ValidationReport& report,
                                                        const ValidationCodeRegistry& registry,
                                                        const std::filesystem::path& package_path,
                                                        const svp::package::PackageLayout& layout,
                                                        const EmbeddingBlockEvidence& blocks,
                                                        EmbeddingSourceLayers& layers,
                                                        const EmbeddingSchemas& schemas,
                                                        const svp::models::ReferenceModelSet& reference_models);

}  // namespace svp::validation
