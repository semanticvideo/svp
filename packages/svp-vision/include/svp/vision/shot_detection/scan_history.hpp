#pragma once

// What the shot detector remembers of the scan: a few numbers for every frame
// (content and luma histogram change from the frame before, mean intensity,
// black or not, dense_scan/black_picture.hpp), and the last few frames whole, for comparisons between frames that are not
// neighbours. Memory stays bounded however long the source is.

#include "svp/vision/shot_detection/frame_comparison.hpp"

#include <cstddef>
#include <deque>
#include <vector>

namespace svp::vision::shot_detection {

class ScanHistory {
 public:
  // Keeps the last `kept_frames` frames whole.
  explicit ScanHistory(std::size_t kept_frames);

  void add(const dense_scan::DenseScanFrame& frame, const dense_scan::FrameSignals& signals);

  // Frames added so far.
  [[nodiscard]] std::size_t size() const { return content_.size(); }
  [[nodiscard]] double content(std::size_t frame) const { return content_.at(frame); }
  [[nodiscard]] double intensity(std::size_t frame) const { return intensity_.at(frame); }
  [[nodiscard]] bool dark(std::size_t frame) const { return dark_.at(frame); }
  // Luma histogram correlation with the frame before; 1 for the first frame.
  [[nodiscard]] double histogram_correlation(std::size_t frame) const {
    return histogram_correlation_.at(frame);
  }
  [[nodiscard]] const std::vector<bool>& dark_frames() const { return dark_; }

  // A frame still kept whole. Throws std::logic_error for one that is not: a
  // detector asked for more history than the policy sized it for.
  [[nodiscard]] const KeptFrame& kept(std::size_t frame) const;

 private:
  std::size_t kept_frames_;
  std::vector<double> content_;
  std::vector<double> intensity_;
  std::vector<bool> dark_;
  std::vector<double> histogram_correlation_;
  std::deque<KeptFrame> kept_;
};

// The boundary of a blended transition between `start` and `end` (both kept):
// the first frame after start that holds at least kBlendBoundaryShare of the
// end picture, or end.
[[nodiscard]] std::size_t blend_boundary(const ScanHistory& history, std::size_t start,
                                         std::size_t end);

}  // namespace svp::vision::shot_detection
