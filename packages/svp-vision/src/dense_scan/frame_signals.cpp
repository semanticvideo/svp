#include "svp/vision/dense_scan/frame_signals.hpp"

#include "svp/vision/dense_scan/dense_scan_policy.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <stdexcept>

namespace svp::vision::dense_scan {
namespace {

// Hue in turns (0..1) of the six sectors of the HSV hexcone.
constexpr double kHueSectors = 6.0;

HsvComponents to_hsv(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
  const int high = std::max({red, green, blue});
  const int low = std::min({red, green, blue});
  const int chroma = high - low;
  HsvComponents cell;
  cell.value = static_cast<double>(high) / kMaxCode;
  if (high == 0 || chroma == 0) return cell;
  cell.saturation = static_cast<double>(chroma) / high;
  double sector = 0.0;
  if (high == red) {
    sector = static_cast<double>(green - blue) / chroma;
    if (sector < 0.0) sector += kHueSectors;
  } else if (high == green) {
    sector = static_cast<double>(blue - red) / chroma + 2.0;
  } else {
    sector = static_cast<double>(red - green) / chroma + 4.0;
  }
  cell.hue = sector / kHueSectors;
  return cell;
}

// Distance between two hues on the hue circle, 0..0.5 turns, scaled to 0..1.
double hue_distance(double left, double right) {
  const double turn = std::abs(left - right);
  return 2.0 * std::min(turn, 1.0 - turn);
}

}  // namespace

std::uint32_t cells_at_or_below(const std::array<std::uint32_t, kLumaHistogramBins>& histogram,
                                int code) {
  std::uint32_t cells = 0;
  for (int bin = 0; bin <= std::min(code, kMaxCode); ++bin) {
    cells += histogram[static_cast<std::size_t>(bin)];
  }
  return cells;
}

std::uint32_t cells_at_or_above(const std::array<std::uint32_t, kLumaHistogramBins>& histogram,
                                int code) {
  std::uint32_t cells = 0;
  for (int bin = std::max(code, 0); bin <= kMaxCode; ++bin) {
    cells += histogram[static_cast<std::size_t>(bin)];
  }
  return cells;
}

FrameSignals FrameSignalExtractor::measure(const DenseScanFrame& frame) {
  if (frame.rgb.size() != kFrameBytes) {
    throw std::invalid_argument("a dense scan frame must hold one scan raster");
  }
  FrameSignals signals;
  signals.index = frame.index;

  const bool has_previous = previous_rgb_.size() == kFrameBytes;
  std::vector<HsvComponents> hsv(kRasterCells);
  std::uint64_t luma_sum = 0;
  int luma_low = kMaxCode;
  int luma_high = 0;
  double hue_sum = 0.0;
  double saturation_sum = 0.0;
  double value_sum = 0.0;
  std::uint64_t rgb_delta_sum = 0;
  double hue_delta_sum = 0.0;
  double saturation_delta_sum = 0.0;
  double value_delta_sum = 0.0;

  for (std::size_t cell = 0; cell < kRasterCells; ++cell) {
    const std::size_t at = cell * kBytesPerPixel;
    const std::uint8_t red = frame.rgb[at];
    const std::uint8_t green = frame.rgb[at + 1];
    const std::uint8_t blue = frame.rgb[at + 2];
    const int luma = luma_code(red, green, blue);
    luma_sum += static_cast<std::uint64_t>(luma);
    luma_low = std::min(luma_low, luma);
    luma_high = std::max(luma_high, luma);
    ++signals.luma_histogram[static_cast<std::size_t>(luma)];

    const HsvComponents components = to_hsv(red, green, blue);
    hsv[cell] = components;
    hue_sum += components.hue;
    saturation_sum += components.saturation;
    value_sum += components.value;

    if (has_previous) {
      for (std::size_t channel = 0; channel < kBytesPerPixel; ++channel) {
        rgb_delta_sum += static_cast<std::uint64_t>(
            std::abs(static_cast<int>(frame.rgb[at + channel]) -
                     static_cast<int>(previous_rgb_[at + channel])));
      }
      const HsvComponents& before = previous_hsv_[cell];
      hue_delta_sum += hue_distance(components.hue, before.hue);
      saturation_delta_sum += std::abs(components.saturation - before.saturation);
      value_delta_sum += std::abs(components.value - before.value);
    }
  }

  const double cells = static_cast<double>(kRasterCells);
  signals.luma_mean = static_cast<double>(luma_sum) / (cells * kMaxCode);
  signals.luma_min = static_cast<double>(luma_low) / kMaxCode;
  signals.luma_max = static_cast<double>(luma_high) / kMaxCode;
  signals.hue_mean = hue_sum / cells;
  signals.saturation_mean = saturation_sum / cells;
  signals.value_mean = value_sum / cells;

  if (has_previous) {
    FrameChange change;
    change.rgb_delta_mean =
        static_cast<double>(rgb_delta_sum) / (static_cast<double>(kFrameBytes) * kMaxCode);
    change.hue_delta_mean = hue_delta_sum / cells;
    change.saturation_delta_mean = saturation_delta_sum / cells;
    change.value_delta_mean = value_delta_sum / cells;
    std::uint64_t histogram_distance = 0;
    for (std::size_t bin = 0; bin < kLumaHistogramBins; ++bin) {
      const std::int64_t difference = static_cast<std::int64_t>(signals.luma_histogram[bin]) -
                                      static_cast<std::int64_t>(previous_histogram_[bin]);
      histogram_distance += static_cast<std::uint64_t>(std::llabs(difference));
    }
    change.luma_histogram_delta = static_cast<double>(histogram_distance) / (2.0 * cells);
    signals.change = change;
  }

  previous_rgb_.assign(frame.rgb.begin(), frame.rgb.end());
  previous_hsv_ = std::move(hsv);
  previous_histogram_ = signals.luma_histogram;
  return signals;
}

}  // namespace svp::vision::dense_scan
