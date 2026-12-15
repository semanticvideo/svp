#pragma once

#include "svp/vision/face_capture/face_frame_analysis.hpp"

#include <cstdint>
#include <vector>

namespace svp::vision::face_capture {

// `square` of the frame at kSnapshotEdgePx x kSnapshotEdgePx, packed 8-bit
// RGB, black where the square leaves the frame.
[[nodiscard]] std::vector<std::uint8_t> cut_snapshot(const FaceFrameView& frame,
                                                     const SnapshotSquare& square);

}  // namespace svp::vision::face_capture
