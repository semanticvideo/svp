#pragma once

// Per-frame signals of the dense scan (dense_frame_scan.hpp), general enough
// for every reader of the scan: brightness and its distribution, colour, and
// how much the frame changed from the one before. Picture health reads them
// today; the shot detector of RC2 §5.4 (HSV content delta, rolling-delta
// thresholds, fade and black thresholds, Y-histogram delta) can read the same
// signals from the same scan instead of decoding the source again.
//
// Every value is measured on the scan raster (dense_scan_policy.hpp) and is
// deterministic: integer luma, and sums taken in raster order.

#include "svp/vision/dense_scan/dense_frame_scan.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace svp::vision::dense_scan {

// One bin per 8-bit luma code.
inline constexpr std::size_t kLumaHistogramBins = 256;
inline constexpr int kMaxCode = 255;

// Luma (Y') of an 8-bit gamma-encoded RGB cell with the BT.709 coefficients,
// rounded to an 8-bit code with integer arithmetic.
[[nodiscard]] constexpr int luma_code(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
  // BT.709 luma weights, scaled by 10000 so they stay integers.
  constexpr int kRed = 2126;
  constexpr int kGreen = 7152;
  constexpr int kBlue = 722;
  constexpr int kScale = kRed + kGreen + kBlue;
  return (kRed * red + kGreen * green + kBlue * blue + kScale / 2) / kScale;
}

// HSV components of one cell, each 0..1 (hue in turns).
struct HsvComponents {
  double hue = 0.0;
  double saturation = 0.0;
  double value = 0.0;
};

// HSV of one gamma-encoded 8-bit RGB cell (the hexcone model).
[[nodiscard]] HsvComponents hsv_components(std::uint8_t red, std::uint8_t green,
                                           std::uint8_t blue);

// Distance between two hues on the hue circle, scaled so opposite hues are 1.
[[nodiscard]] double hue_distance(double left, double right);

// How the frame differs from the frame before it in the scan.
struct FrameChange {
  // Mean absolute difference over every channel of every cell, 0..1.
  double rgb_delta_mean = 0.0;
  // Mean absolute difference of each HSV component, 0..1; hue on its circle.
  double hue_delta_mean = 0.0;
  double saturation_delta_mean = 0.0;
  double value_delta_mean = 0.0;
  // Half the L1 distance between the two luma histograms as fractions of the
  // raster, 0 (same distribution) to 1 (no overlap).
  double luma_histogram_delta = 0.0;
};

struct FrameSignals {
  std::size_t index = 0;
  // Luma over the raster, as fractions of full scale (code / 255).
  double luma_mean = 0.0;
  double luma_min = 0.0;
  double luma_max = 0.0;
  // Raster cells per luma code.
  std::array<std::uint32_t, kLumaHistogramBins> luma_histogram{};
  // Mean HSV components, 0..1.
  double hue_mean = 0.0;
  double saturation_mean = 0.0;
  double value_mean = 0.0;
  // Empty for the first frame of the scan.
  std::optional<FrameChange> change;
};

// Cells of `histogram` at or below `code`, and at or above it.
[[nodiscard]] std::uint32_t cells_at_or_below(
    const std::array<std::uint32_t, kLumaHistogramBins>& histogram, int code);
[[nodiscard]] std::uint32_t cells_at_or_above(
    const std::array<std::uint32_t, kLumaHistogramBins>& histogram, int code);

// Measures frames in scan order; each measurement compares the frame with the
// one measured before it.
class FrameSignalExtractor {
 public:
  [[nodiscard]] FrameSignals measure(const DenseScanFrame& frame);

 private:
  std::vector<std::uint8_t> previous_rgb_;
  std::vector<HsvComponents> previous_hsv_;
  std::array<std::uint32_t, kLumaHistogramBins> previous_histogram_{};
};

}  // namespace svp::vision::dense_scan
