#pragma once

#include "equivalence/embedding_block_pairing.hpp"
#include "equivalence/equivalence_ledger.hpp"

#include "svp/blocks/block_stream.hpp"

#include <string>
#include <string_view>

namespace svp::validation::equivalence {

// Compares two SVPB block streams (RC2 Sections 14.5 and 5.16.2). Block
// structure (count, offsets, header fields, compressed and uncompressed
// sizes) is exact. Payloads whose bytes differ are decoded and compared by
// the Default Equivalence Profile v1 rule of the block type: depth
// MAE/p99/Spearman, embedding cosine, mask IoU and boundary displacement.
// Every block is recorded in the ledger under block_source_key() so digest
// fields that reference it can be resolved.
void compare_block_stream_entry(std::string_view entry,
                                svp::blocks::BlockType block_type,
                                const std::string& left_bytes,
                                const std::string& right_bytes,
                                EquivalenceLedger& ledger);

// Compares two embedding block streams through the pairing of their records
// (Section 5.16.2 "Embeddings"). Each pair's blocks are located by its
// records' block_offset. Header fields are exact except the derived locators
// (block offset and compressed size); payloads whose bytes differ are decoded
// and compared by the cosine rule. Every outcome is recorded under the pair's
// source key, which decides the pair's derived locators and digests. A key in
// one package only is a missing mapping, and a block that no record
// references cannot be paired; both are not_equivalent.
void compare_paired_embedding_block_streams(std::string_view entry,
                                            const std::string& left_bytes,
                                            const std::string& right_bytes,
                                            const EmbeddingPairing& pairing,
                                            EquivalenceLedger& ledger);

}  // namespace svp::validation::equivalence
