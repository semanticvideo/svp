#pragma once

// RC2 §14.3, §14.4 and §17.3: every depth and mask index record names a block
// of its layer's stream and carries the offsets, sizes and digests of that
// block's verified header. §17.6 item 2 takes the block manifest from these
// records, so a record that differs is reported as
// ERR_CORE_INDEX_MANIFEST_INVALID at the record, whatever digest the index
// manifest commits to. Embedding records have the same comparison among their
// own checks (embedding_record_validation.hpp).

#include "block_stream_evidence.hpp"
#include "svp/package/package_layout.hpp"
#include "svp/validation/code_registry.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>
#include <string_view>

namespace svp::validation {

// Compares the records of `index_entry` with the blocks of `blocks_entry`.
// Records of blocks the traversal rejected, or never reached because of a
// broken block, keep that block's finding. An index that is absent or cannot be read is reported by the block stream and
// block manifest checks.
void add_spatial_block_record_findings(ValidationReport& report,
                                       const ValidationCodeRegistry& registry,
                                       const std::filesystem::path& package_path,
                                       const svp::package::PackageLayout& layout,
                                       std::string_view index_entry,
                                       std::string_view blocks_entry,
                                       const BlockStreamEvidence& blocks);

}  // namespace svp::validation
