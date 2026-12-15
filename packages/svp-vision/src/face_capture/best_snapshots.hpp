#pragma once

#include "svp/vision/face_capture/face_appearance_builder.hpp"

#include <cstddef>
#include <vector>

namespace svp::vision::face_capture {

// The pictures an appearance keeps while it grows: its
// kSnapshotsPerAppearance most confident ones, the earlier first among
// equals. A picture that falls out is freed at once, so a long appearance
// holds no more pictures than a short one.
class BestSnapshots {
 public:
  // Call in the order of `detection_index`.
  void offer(std::size_t detection_index, FaceObservation& face);

  // In rank order.
  [[nodiscard]] std::vector<FaceSnapshotEntry> take();

 private:
  struct Candidate {
    double confidence = 0.0;
    FaceSnapshotEntry entry;
  };
  std::vector<Candidate> candidates_;
};

}  // namespace svp::vision::face_capture
