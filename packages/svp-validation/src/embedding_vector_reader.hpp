#pragma once

// Decodes single vectors of verified embedding blocks. Blocks are read in one
// forward pass over the stored entry and their payloads streamed
// (svp/blocks/block_payload_reader.hpp), so however large a block claims to
// be, only the vectors asked for are ever held, one at a time.

#include "block_stream_evidence.hpp"
#include "embedding_records.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace svp::validation {

// Bytes per stored float32 component (RC2 §16.2: dtype 4, float32).
inline constexpr std::size_t kFloat32Bytes = 4;

// One vector: the offset of its block's header and its slot in the block.
struct EmbeddingSlot {
  std::uint64_t block_offset = 0;
  std::uint32_t slot = 0;

  auto operator<=>(const EmbeddingSlot&) const = default;
};

// The little-endian float32 bytes of one vector, valid during the call.
using EmbeddingSlotVisitor =
    std::function<void(const EmbeddingSlot& slot, std::span<const std::byte> vector)>;
using EmbeddingSlotFailure =
    std::function<void(const EmbeddingSlot& slot, const std::string& message)>;

// Visits each of `slots` in ascending order. Every slot must be below the
// extent_0 of a block the traversal found valid; slots of other blocks are
// left out. A slot whose block cannot be read or decoded is passed to
// on_failure instead; when the entry cannot be read at all, every remaining
// slot is.
void read_embedding_slots(const std::filesystem::path& package_path,
                          const BlockStreamEvidence& evidence,
                          const std::set<EmbeddingSlot>& slots,
                          const EmbeddingSlotVisitor& visit,
                          const EmbeddingSlotFailure& on_failure);

// The float32 values of little-endian bytes; the byte count must be a
// multiple of four.
[[nodiscard]] std::vector<float> decode_little_endian_float32(std::span<const std::byte> bytes);

// The vectors of `rows` that record validation accepted, decoded from the
// block and slot it resolved for each. A row without an accepted vector, or
// whose block cannot be read again, is left out.
[[nodiscard]] std::map<const EmbeddingRowRecord*, std::vector<float>> read_embedding_row_vectors(
    const std::filesystem::path& package_path, const std::set<const EmbeddingRowRecord*>& rows);

}  // namespace svp::validation
