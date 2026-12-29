#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace svp::vision::camera_shake {

// Which timed frames lie on one forward timeline: the largest set of them
// whose times rise in decode order, and among sets as large, the one that
// keeps the earliest decoded frames. A frame with a corrupt jump forward, a
// repeated time, or a time from before a reset falls outside it, and frames
// on either side of it stay in.
[[nodiscard]] std::vector<bool> rising_frames(
    const std::vector<std::optional<std::int64_t>>& times);

}  // namespace svp::vision::camera_shake
