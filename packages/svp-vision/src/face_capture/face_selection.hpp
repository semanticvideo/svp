#pragma once

// Which detections of a frame the policy keeps (RC2 §13.5.2).

#include "yunet_decoder.hpp"

#include <cstddef>
#include <vector>

namespace svp::vision::face_capture {

struct SelectedFaces {
  // Highest confidence first. Equal confidence keeps the detector's order:
  // the finer grid first, then top to bottom, then left to right.
  std::vector<FoundFace> faces;
  // Dropped by kMaxDetectionsPerFrame alone.
  std::size_t over_cap = 0;
};

// Cuts each box to the frame, drops what is too uncertain or too small,
// keeps the first of every group of duplicates in the order above, and
// limits what is left. `found` is in face-frame pixels and in the detector's
// order. A face without finite points is dropped with the uncertain ones.
[[nodiscard]] SelectedFaces select_faces(const std::vector<FoundFace>& found,
                                         const FrameSize& face_frame,
                                         const FrameSize& source_display);

}  // namespace svp::vision::face_capture
