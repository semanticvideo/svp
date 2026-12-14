#pragma once

// Decodes the payloads of verified embedding blocks with the shared block
// payload routine (svp/blocks/block_payload.hpp) and its size bound. Blocks
// are read in one forward pass over the stored entry, one block in memory at
// a time.

#include "embedding_block_evidence.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <set>
#include <span>
#include <string>

namespace svp::validation {

// The decompressed little-endian float32 payload of one block.
using EmbeddingPayloadVisitor =
    std::function<void(std::uint64_t block_offset, std::span<const std::byte> payload)>;
using EmbeddingPayloadFailure =
    std::function<void(std::uint64_t block_offset, const std::string& message)>;

// Visits the payload of every block in `block_offsets` that the traversal
// found valid, in ascending offset order. A block that cannot be read or
// decoded is passed to on_failure instead; when the entry cannot be read at
// all, every remaining block is.
void read_embedding_block_payloads(const std::filesystem::path& package_path,
                                   const EmbeddingBlockEvidence& evidence,
                                   const std::set<std::uint64_t>& block_offsets,
                                   const EmbeddingPayloadVisitor& visit,
                                   const EmbeddingPayloadFailure& on_failure);

// The float32 values of a little-endian payload; the byte count must be a
// multiple of four.
[[nodiscard]] std::vector<float> decode_little_endian_float32(std::span<const std::byte> payload);

}  // namespace svp::validation
