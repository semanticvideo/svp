#pragma once

#include "equivalence/equivalence_ledger.hpp"

#include "svp/blocks/block_stream.hpp"

#include <cstddef>
#include <span>
#include <string>

namespace svp::validation::equivalence {

// Identifies one block pair for findings.
struct BlockPairContext {
  std::string entry;
  std::string location;   // "block <n> @<offset>"
  std::string source_key; // block_source_key(entry, offset)
};

// Section 5.16.2 compares embedding vectors by cosine similarity, which a
// NaN or infinite value does not have. Marks the pair not equivalent and
// returns true when a float32 embedding payload on either side holds one,
// even when both payloads are identical. False for every other block.
bool add_non_finite_embedding_finding(const BlockPairContext& context,
                                      const svp::blocks::BlockHeaderV1& header,
                                      std::span<const std::byte> left,
                                      std::span<const std::byte> right,
                                      EquivalenceLedger& ledger);

// Applies the Section 5.16.2 rule for the block type to two decoded
// payloads that differ. The headers have already matched exactly.
void compare_decoded_block_payloads(const BlockPairContext& context,
                                    const svp::blocks::BlockHeaderV1& header,
                                    std::span<const std::byte> left,
                                    std::span<const std::byte> right,
                                    EquivalenceLedger& ledger);

}  // namespace svp::validation::equivalence
