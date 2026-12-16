#pragma once

// Checks the `source_identity` of the package's frame records (RC2 §12.1).

#include "embedding_source_layers.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

namespace svp::validation {

void add_frame_source_identity_findings(ValidationReport& report,
                                        const ValidationCodeRegistry& registry,
                                        EmbeddingSourceLayers& layers);

}  // namespace svp::validation
