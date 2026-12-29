#include "svp/vision/picture_health/held_picture.hpp"

#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/picture_health/picture_health_policy.hpp"

#include <cstdlib>
#include <stdexcept>

namespace svp::vision::picture_health {
namespace {

constexpr double kMaxCode = 255.0;

}  // namespace

std::optional<double> HeldPictureTracker::measure(const dense_scan::DenseScanFrame& frame) {
  if (frame.rgb.size() != dense_scan::kFrameBytes) {
    throw std::invalid_argument("a dense scan frame must hold one scan raster");
  }
  if (held_.size() == dense_scan::kFrameBytes) {
    std::uint64_t total = 0;
    for (std::size_t at = 0; at < dense_scan::kFrameBytes; ++at) {
      total += static_cast<std::uint64_t>(
          std::abs(static_cast<int>(frame.rgb[at]) - static_cast<int>(held_[at])));
    }
    const double difference =
        static_cast<double>(total) / (static_cast<double>(dense_scan::kFrameBytes) * kMaxCode);
    if (difference <= kFreezeDeltaCeiling) return difference;
  }
  held_.assign(frame.rgb.begin(), frame.rgb.end());
  return std::nullopt;
}

}  // namespace svp::vision::picture_health
