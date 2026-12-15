#include "best_snapshots.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>
#include <utility>

namespace svp::vision::face_capture {

void BestSnapshots::offer(std::size_t detection_index, FaceObservation& face) {
  // After every candidate that is at least as confident.
  const auto place = std::upper_bound(
      candidates_.begin(), candidates_.end(), face.confidence,
      [](double confidence, const Candidate& kept) { return confidence > kept.confidence; });
  if (place == candidates_.end() && candidates_.size() == kSnapshotsPerAppearance) return;
  candidates_.insert(place, {.confidence = face.confidence,
                             .entry = {.detection_index = detection_index,
                                       .landmarks = face.landmarks,
                                       .jpeg = std::move(face.snapshot_jpeg)}});
  if (candidates_.size() > kSnapshotsPerAppearance) candidates_.pop_back();
}

std::vector<FaceSnapshotEntry> BestSnapshots::take() {
  std::vector<FaceSnapshotEntry> entries;
  for (Candidate& candidate : candidates_) entries.push_back(std::move(candidate.entry));
  candidates_.clear();
  return entries;
}

}  // namespace svp::vision::face_capture
