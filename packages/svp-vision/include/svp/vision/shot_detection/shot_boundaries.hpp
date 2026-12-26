#pragma once

// From the transitions the detector families found to shot boundaries.
// Transitions that overlap, or whose boundaries are closer than the minimum
// shot length, are one transition: a transition through black is named by its
// dark run, any other by its largest change, and families that disagree on
// its type make it an unknown_transition. A boundary closer than the minimum
// shot length to the one before it, to the first frame, or to the end of the
// scan is dropped.

#include "svp/vision/shot_detection/transition.hpp"

#include <cstddef>
#include <vector>

namespace svp::vision::shot_detection {

// `transitions` in the order the families found them: dark runs, change
// runs, then blends, over a scan of `frame_count` frames. Returns one
// transition per boundary, in frame order.
[[nodiscard]] std::vector<Transition> resolve_boundaries(std::vector<Transition> transitions,
                                                         std::size_t min_shot_frames,
                                                         std::size_t frame_count);

}  // namespace svp::vision::shot_detection
