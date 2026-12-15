#pragma once

// What the verified traversal of a depth, mask or embedding block stream
// learned about each block: where it starts, its parsed header, and whether
// the traversal found it valid. Record checks resolve rows against it and
// compare and decode only valid blocks; an invalid block keeps its own block
// finding and is not reported again.

#include "svp/blocks/block_stream.hpp"

#include <cstdint>
#include <map>
#include <optional>

namespace svp::validation {

struct BlockLocation {
  svp::blocks::BlockHeaderV1 header;
  // No traversal issue at the header or the payload of this block.
  bool valid = false;
};

struct BlockStreamEvidence {
  // The block stream entry exists and was traversed.
  bool traversed = false;
  // Every block the traversal reached, by header offset.
  std::map<std::uint64_t, BlockLocation> blocks;
  // Where the traversal lost the sequence of blocks (svp/blocks/block_stream.hpp).
  std::optional<std::uint64_t> sequence_lost_at;

  // Whether `blocks` holds every block that starts at `offset`. Past the point
  // where the sequence was lost the broken block there is the finding, and an
  // offset that matches no block proves nothing about its record (RC2 §23.6).
  [[nodiscard]] bool settles(std::uint64_t offset) const {
    return !sequence_lost_at.has_value() || offset < *sequence_lost_at;
  }
};

}  // namespace svp::validation
