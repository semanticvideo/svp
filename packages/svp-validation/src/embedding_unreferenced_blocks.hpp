#pragma once

// RC2 §16.2.3 rule 4: the embedding block stream holds only blocks that
// embedding rows reference, so a stream may be nonempty only when the index
// maps rows onto it. Every block the verified traversal reached that no row
// names by block_offset is an invalid block mapping, which §23.6 reports as
// ERR_EMBEDDING_RECORD_INVALID. Blocks the traversal already rejected keep
// their own block finding.

#include "embedding_block_evidence.hpp"
#include "embedding_records.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

namespace svp::validation {

void add_unreferenced_embedding_block_findings(ValidationReport& report,
                                               const ValidationCodeRegistry& registry,
                                               const EmbeddingBlockEvidence& blocks,
                                               const EmbeddingRecordSet& records);

}  // namespace svp::validation
