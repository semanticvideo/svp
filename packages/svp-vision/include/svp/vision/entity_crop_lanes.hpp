#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// How many decode lanes a local entity crop batch may use, from the host's
// measured CPUs and live memory pressure.

#include <cstddef>

namespace svp::vision {

// One, unless memory pressure is normal; then the host's logical CPUs less
// the inference helper threads `inference_intra_op_threads` reserves.
[[nodiscard]] std::size_t local_entity_crop_lanes(int inference_intra_op_threads);

// False once the kernel reports memory pressure above normal.
[[nodiscard]] bool entity_crop_memory_allows_parallel_group();

}  // namespace svp::vision
