#pragma once

// The held picture a freeze is measured against, as FFmpeg freezedetect
// measures it: each frame is compared with the first frame of the picture
// being held, not with the frame before, so a picture that changes slowly
// (a drawing growing on a whiteboard) stops being held once it has changed
// by more than kFreezeDeltaCeiling in total.

#include "svp/vision/dense_scan/dense_frame_scan.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace svp::vision::picture_health {

class HeldPictureTracker {
 public:
  // The mean absolute difference over every channel of every cell (0..1)
  // between `frame` and the held picture when it is at most
  // kFreezeDeltaCeiling; empty when `frame` differs by more, or is the first,
  // and becomes the held picture itself.
  [[nodiscard]] std::optional<double> measure(const dense_scan::DenseScanFrame& frame);

 private:
  std::vector<std::uint8_t> held_;
};

}  // namespace svp::vision::picture_health
