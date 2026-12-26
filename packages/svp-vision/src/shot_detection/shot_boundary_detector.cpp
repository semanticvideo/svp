#include "svp/vision/shot_detection/shot_boundary_detector.hpp"

#include "svp/vision/shot_detection/shot_boundaries.hpp"

namespace svp::vision::shot_detection {

ShotBoundaryDetector::ShotBoundaryDetector(std::optional<std::int64_t> frame_duration_us)
    : counts_(source_frame_counts(frame_duration_us)),
      history_(counts_.kept_frames),
      runs_(history_, counts_),
      darks_(history_, counts_),
      blends_(history_, counts_) {}

void ShotBoundaryDetector::add(const dense_scan::DenseScanFrame& frame,
                               const dense_scan::FrameSignals& signals) {
  history_.add(frame, signals);
  runs_.frame_added();
  darks_.frame_added();
  blends_.frame_added();
}

std::vector<Transition> ShotBoundaryDetector::finish() {
  runs_.finish();
  darks_.finish();
  blends_.finish();
  std::vector<Transition> found = darks_.transitions();
  found.insert(found.end(), runs_.transitions().begin(), runs_.transitions().end());
  found.insert(found.end(), blends_.transitions().begin(), blends_.transitions().end());
  return resolve_boundaries(std::move(found), counts_.min_shot, history_.size());
}

}  // namespace svp::vision::shot_detection
