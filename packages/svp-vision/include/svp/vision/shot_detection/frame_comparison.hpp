#pragma once

// One scanned frame as the shot detector keeps it, and the comparisons it
// makes between any two kept frames (not only neighbours): content change,
// luma histogram correlation, and how well a frame is a blend of two others.

#include "svp/vision/dense_scan/dense_frame_scan.hpp"
#include "svp/vision/dense_scan/frame_signals.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace svp::vision::shot_detection {

struct KeptFrame {
  std::size_t index = 0;
  std::vector<std::uint8_t> rgb;
  std::vector<dense_scan::HsvComponents> hsv;
  // Whether each raster cell is black (dense_scan/black_picture.hpp).
  std::vector<bool> black_cells;
  std::array<std::uint32_t, dense_scan::kLumaHistogramBins> luma_histogram{};
};

[[nodiscard]] KeptFrame keep_frame(const dense_scan::DenseScanFrame& frame,
                                   const dense_scan::FrameSignals& signals);

// Mean RGB code of a scanned frame, 0..255.
[[nodiscard]] double mean_intensity(const dense_scan::DenseScanFrame& frame);

// Content change between two kept frames (shot_detection_policy.hpp), over
// the cells that are not black in either frame, or over every cell when all
// of them are black in both.
[[nodiscard]] double content_between(const KeptFrame& left, const KeptFrame& right);

// Pearson correlation of two luma histograms (1 when they match, and when
// either is flat).
[[nodiscard]] double histogram_correlation(const KeptFrame& left, const KeptFrame& right);

// `middle` as the mix (1 - share) * start + share * end that fits it best:
// the share, and the mean absolute error of that mix as a fraction of the mean
// absolute difference between start and end. A residual above 1 when start
// and end are the same picture.
struct BlendFit {
  double share = 0.0;
  double residual = 0.0;
};
[[nodiscard]] BlendFit blend_fit(const KeptFrame& start, const KeptFrame& middle,
                                 const KeptFrame& end);

}  // namespace svp::vision::shot_detection
