#pragma once

// What the verified traversal of a depth, mask or embedding block stream
// learned about each block: where it starts, its parsed header, and whether
// the traversal found it valid. Record checks resolve rows against it and
// compare and decode only valid blocks; an invalid block keeps its own block
// finding and is not reported again.

#include "svp/blocks/block_stream.hpp"

#include <cstdint>
#include <map>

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
};

}  // namespace svp::validation
