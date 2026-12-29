#pragma once

// Shot boundary detection over the dense scan (RC2 §5.4): fed every scanned
// frame in order, it runs the detector families side by side and resolves
// their transitions into boundaries once the scan ends.

#include "svp/vision/shot_detection/blend_windows.hpp"
#include "svp/vision/shot_detection/change_runs.hpp"
#include "svp/vision/shot_detection/dark_transitions.hpp"
#include "svp/vision/shot_detection/scan_history.hpp"
#include "svp/vision/shot_detection/shot_detection_policy.hpp"
#include "svp/vision/shot_detection/transition.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace svp::vision::shot_detection {

class ShotBoundaryDetector {
 public:
  // `frame_duration_us`: the source's nominal frame duration, when it states
  // a frame rate (dense_frame_scan.hpp).
  explicit ShotBoundaryDetector(std::optional<std::int64_t> frame_duration_us);

  void add(const dense_scan::DenseScanFrame& frame, const dense_scan::FrameSignals& signals);

  // The boundaries, in frame order. Call once, after the last frame.
  [[nodiscard]] std::vector<Transition> finish();

  // Whether each scanned frame is dark (RGB intensity thresholding).
  [[nodiscard]] const std::vector<bool>& dark_frames() const { return history_.dark_frames(); }
  [[nodiscard]] const SourceFrameCounts& counts() const { return counts_; }

 private:
  SourceFrameCounts counts_;
  ScanHistory history_;
  ChangeRuns runs_;
  DarkTransitions darks_;
  BlendWindows blends_;
};

}  // namespace svp::vision::shot_detection
