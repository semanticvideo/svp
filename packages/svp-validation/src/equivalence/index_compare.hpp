#pragma once

#include "equivalence/embedding_block_pairing.hpp"
#include "equivalence/equivalence_ledger.hpp"

#include <filesystem>
#include <string_view>

namespace svp::validation::equivalence {

// Source-layer-aware logical comparison of two index/index.sqlite entries
// (RC2 Section 17.5). Raw SQLite bytes are never compared: both databases
// are read through the canonical logical row stream, rows are matched by
// their exact-class columns, and the remaining columns use the Section 17.5
// numerical or source-payload-hash handling. vector_index rows pair by
// DefaultEquivalenceProfileV1::kVectorIndexPairingKey. With an embedding
// pairing, embedding binary_blocks rows pair by the pairing key of their
// owning record and their derived locators and digests are decided by that
// pair's vectors; without one they keep the block_id match and exact
// locators.
void compare_index_entry(std::string_view entry,
                         const std::filesystem::path& left_package,
                         const std::filesystem::path& right_package,
                         bool normalize_build_metadata,
                         const EmbeddingPairing* pairing,
                         EquivalenceLedger& ledger);

// The one difference two byte-identical index entries can have: a vector
// that is not finite is never equivalent, not even to its own copy. Reads
// the vector table of either package.
void compare_identical_index_entry(std::string_view entry,
                                   const std::filesystem::path& package,
                                   EquivalenceLedger& ledger);

}  // namespace svp::validation::equivalence
