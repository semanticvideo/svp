#include "svp/vision/shot_detection/frame_comparison.hpp"

#include "svp/vision/dense_scan/black_picture.hpp"
#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/shot_detection/shot_detection_policy.hpp"

#include <cmath>
#include <limits>

namespace svp::vision::shot_detection {
namespace {

// Hue, saturation and value weigh equally in a content change.
constexpr double kHsvComponents = 3.0;

}  // namespace

KeptFrame keep_frame(const dense_scan::DenseScanFrame& frame,
                     const dense_scan::FrameSignals& signals) {
  KeptFrame kept;
  kept.index = frame.index;
  kept.rgb.assign(frame.rgb.begin(), frame.rgb.end());
  kept.hsv.reserve(dense_scan::kRasterCells);
  kept.black_cells.reserve(dense_scan::kRasterCells);
  for (std::size_t at = 0; at < kept.rgb.size(); at += dense_scan::kBytesPerPixel) {
    kept.hsv.push_back(
        dense_scan::hsv_components(kept.rgb[at], kept.rgb[at + 1], kept.rgb[at + 2]));
    kept.black_cells.push_back(dense_scan::is_black_cell(
        dense_scan::luma_code(kept.rgb[at], kept.rgb[at + 1], kept.rgb[at + 2])));
  }
  kept.luma_histogram = signals.luma_histogram;
  return kept;
}

double mean_intensity(const dense_scan::DenseScanFrame& frame) {
  std::uint64_t sum = 0;
  for (const std::uint8_t code : frame.rgb) sum += code;
  return static_cast<double>(sum) / static_cast<double>(frame.rgb.size());
}

double content_between(const KeptFrame& left, const KeptFrame& right) {
  bool any_lit = false;
  for (std::size_t cell = 0; cell < left.hsv.size() && !any_lit; ++cell) {
    any_lit = !left.black_cells[cell] || !right.black_cells[cell];
  }
  double hue = 0.0;
  double saturation = 0.0;
  double value = 0.0;
  std::size_t counted = 0;
  for (std::size_t cell = 0; cell < left.hsv.size(); ++cell) {
    if (any_lit && left.black_cells[cell] && right.black_cells[cell]) continue;
    hue += dense_scan::hue_distance(left.hsv[cell].hue, right.hsv[cell].hue);
    saturation += std::abs(left.hsv[cell].saturation - right.hsv[cell].saturation);
    value += std::abs(left.hsv[cell].value - right.hsv[cell].value);
    ++counted;
  }
  if (counted == 0) return 0.0;
  const double cells = static_cast<double>(counted);
  return (hue / cells + saturation / cells + value / cells) / kHsvComponents * kContentScale;
}

double histogram_correlation(const KeptFrame& left, const KeptFrame& right) {
  const double bins = static_cast<double>(dense_scan::kLumaHistogramBins);
  double left_mean = 0.0;
  double right_mean = 0.0;
  for (std::size_t bin = 0; bin < dense_scan::kLumaHistogramBins; ++bin) {
    left_mean += left.luma_histogram[bin];
    right_mean += right.luma_histogram[bin];
  }
  left_mean /= bins;
  right_mean /= bins;
  double cross = 0.0;
  double left_square = 0.0;
  double right_square = 0.0;
  for (std::size_t bin = 0; bin < dense_scan::kLumaHistogramBins; ++bin) {
    const double l = left.luma_histogram[bin] - left_mean;
    const double r = right.luma_histogram[bin] - right_mean;
    cross += l * r;
    left_square += l * l;
    right_square += r * r;
  }
  const double scale = std::sqrt(left_square * right_square);
  return scale == 0.0 ? 1.0 : cross / scale;
}

BlendFit blend_fit(const KeptFrame& start, const KeptFrame& middle, const KeptFrame& end) {
  double along = 0.0;
  double span = 0.0;
  for (std::size_t at = 0; at < start.rgb.size(); ++at) {
    const double difference = static_cast<double>(end.rgb[at]) - start.rgb[at];
    along += (static_cast<double>(middle.rgb[at]) - start.rgb[at]) * difference;
    span += difference * difference;
  }
  if (span == 0.0) return {.share = 0.0, .residual = std::numeric_limits<double>::infinity()};
  const double share = along / span;
  double error = 0.0;
  double distance = 0.0;
  for (std::size_t at = 0; at < start.rgb.size(); ++at) {
    const double difference = static_cast<double>(end.rgb[at]) - start.rgb[at];
    error += std::abs(middle.rgb[at] - (start.rgb[at] + share * difference));
    distance += std::abs(difference);
  }
  return {.share = share, .residual = error / distance};
}

}  // namespace svp::vision::shot_detection
