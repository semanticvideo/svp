#pragma once

// Gradual transitions: windows of frames whose middle frames are mixes of the
// frames at the two ends (shot_detection_policy.hpp). Every frame is tested as
// the end of windows of a few lengths, once the frames after the window are
// scanned too; the windows one dissolve passes are grouped by their boundary
// frame into one transition.

#include "svp/vision/shot_detection/scan_history.hpp"
#include "svp/vision/shot_detection/shot_detection_policy.hpp"
#include "svp/vision/shot_detection/transition.hpp"

#include <cstddef>
#include <vector>

namespace svp::vision::shot_detection {

class BlendWindows {
 public:
  BlendWindows(const ScanHistory& history, const SourceFrameCounts& counts);

  void frame_added();
  // Groups the windows found into transitions.
  void finish();

  [[nodiscard]] const std::vector<Transition>& transitions() const { return transitions_; }

 private:
  struct Window {
    std::size_t boundary = 0;
    std::size_t start = 0;
    std::size_t end = 0;
    double change = 0.0;
  };

  [[nodiscard]] bool blends(std::size_t start, std::size_t end) const;
  // Whether the window's change stands out from the change beside it.
  [[nodiscard]] bool stands_out(std::size_t start, std::size_t end, double change) const;
  void test_window(std::size_t start, std::size_t end);

  const ScanHistory& history_;
  SourceFrameCounts counts_;
  std::vector<Window> windows_;
  std::vector<Transition> transitions_;
};

}  // namespace svp::vision::shot_detection
