#pragma once

#include "embedding_index_validation.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>
#include <set>
#include <string>

namespace svp::validation {

// Reports every RC2 §17 table missing from `table_names`, the index's user
// tables. The embedding index checks skip a check whose table is absent, so a
// caller that runs them also runs this.
void add_required_index_table_findings(ValidationReport& report,
                                       const ValidationCodeRegistry& registry,
                                       const std::set<std::string>& table_names);

void add_index_findings(ValidationReport& report,
                        const ValidationCodeRegistry& registry,
                        const std::filesystem::path& package_path,
                        const svp::package::PackageLayout& layout,
                        const std::filesystem::path& schema_root,
                        const EmbeddingIndexInputs& embeddings);

}  // namespace svp::validation
