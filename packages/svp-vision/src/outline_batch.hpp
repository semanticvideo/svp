#pragma once

#include "tracking_measurement.hpp"
#include "svp/vision/visual_entity_tracker.hpp"

#include <opencv2/core.hpp>

namespace svp::vision::visual_entity_internal {

// Count actual concurrent windows on this host, including calibration sweeps.
// An idle slot costs nothing. A newly active slot shares the next batch.
class ActiveWindow {
 public:
  ActiveWindow();
  ~ActiveWindow();
  ActiveWindow(const ActiveWindow&) = delete;
  ActiveWindow& operator=(const ActiveWindow&) = delete;
};

struct OutlineJob {
  cv::Mat image;  // Shared read-only frame, retained only until the batch joins.
  cv::Rect box;
  int iterations;
  std::size_t region;
  tracking_measurement::Frame* measurement;
};

// One synchronous group at a time. Only accepted boxes enter the queue, so
// no speculation is needed for weak detections or reused motion/depth masks.
class OutlineBatch {
 public:
  explicit OutlineBatch(int planned_threads);
  void append(OutlineJob job, std::vector<TrackedRegion>& regions);
  void finish(std::vector<TrackedRegion>& regions);

 private:
  int host_threads_;
  int limit_;
  std::vector<OutlineJob> jobs_;
};

}  // namespace svp::vision::visual_entity_internal
