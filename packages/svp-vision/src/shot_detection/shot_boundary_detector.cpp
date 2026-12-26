#include "svp/vision/shot_detection/shot_boundary_detector.hpp"

#include "svp/vision/shot_detection/short_dark_runs.hpp"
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
  std::vector<Transition> others = runs_.transitions();
  others.insert(others.end(), blends_.transitions().begin(), blends_.transitions().end());
  std::vector<Transition> found = darks_.transitions();
  const std::vector<Transition> short_darks = place_short_dark_runs(darks_.short_runs(), others, counts_.min_shot);
  found.insert(found.end(), short_darks.begin(), short_darks.end());
  found.insert(found.end(), others.begin(), others.end());
  return resolve_boundaries(std::move(found), counts_.min_shot, history_.size());
}

}  // namespace svp::vision::shot_detection
