#include "svp/vision/shot_detection/scan_history.hpp"

#include "svp/vision/dense_scan/black_picture.hpp"
#include "svp/vision/shot_detection/shot_detection_policy.hpp"

#include <stdexcept>
#include <string>

namespace svp::vision::shot_detection {

ScanHistory::ScanHistory(std::size_t kept_frames) : kept_frames_(kept_frames) {}

void ScanHistory::add(const dense_scan::DenseScanFrame& frame,
                      const dense_scan::FrameSignals& signals) {
  KeptFrame kept = keep_frame(frame, signals);
  content_.push_back(kept_.empty() ? 0.0 : content_between(kept_.back(), kept));
  intensity_.push_back(mean_intensity(frame));
  dark_.push_back(dense_scan::is_black_picture(dense_scan::black_cells(signals)));
  histogram_correlation_.push_back(kept_.empty() ? 1.0 : shot_detection::histogram_correlation(
                                                             kept_.back(), kept));
  kept_.push_back(std::move(kept));
  if (kept_.size() > kept_frames_) kept_.pop_front();
}

const KeptFrame& ScanHistory::kept(std::size_t frame) const {
  const std::size_t oldest = size() - kept_.size();
  if (frame < oldest || frame >= size()) {
    throw std::logic_error("shot detection asked for frame " + std::to_string(frame) +
                           ", which it no longer keeps");
  }
  return kept_[frame - oldest];
}

std::size_t blend_boundary(const ScanHistory& history, std::size_t start, std::size_t end) {
  for (std::size_t frame = start + 1; frame <= end; ++frame) {
    if (blend_fit(history.kept(start), history.kept(frame), history.kept(end)).share >=
        kBlendBoundaryShare) {
      return frame;
    }
  }
  return end;
}

}  // namespace svp::vision::shot_detection
