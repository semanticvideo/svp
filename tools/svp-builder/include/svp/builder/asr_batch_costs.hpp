#pragma once

#include <cstdint>

namespace svp::builder {

// Lease-to-commit seconds outside run_asr_chunk on the same Mac. The first
// lease includes opening the session, supplying the clip and verifying models.
// The repeat uses that session. Keep its size to unbundle the repeat cost
// already included in the sweep's seconds per item.
struct AsrBatchCosts {
  double first_seconds;
  double repeat_seconds;
  std::uint64_t repeat_items;
  std::uint64_t clip_bytes;
};

}  // namespace svp::builder
