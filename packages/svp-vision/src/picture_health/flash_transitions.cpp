#include "svp/vision/picture_health/flash_transitions.hpp"

#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/picture_health/picture_health_policy.hpp"
#include "svp/vision/picture_health/visual_field.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <stdexcept>

namespace svp::vision::picture_health {
namespace {

using dense_scan::kBytesPerPixel;
using dense_scan::kFrameBytes;
using dense_scan::kRasterCells;

constexpr int kCodes = 256;
constexpr double kMaxCode = 255.0;

// sRGB decoding (IEC 61966-2-1), which WCAG's relative luminance is defined
// on: linear below the knee, a 2.4 power curve above it.
constexpr double kSrgbKnee = 0.04045;
constexpr double kSrgbLinearSlope = 12.92;
constexpr double kSrgbOffset = 0.055;
constexpr double kSrgbGamma = 2.4;

// WCAG relative luminance weights (the BT.709 primaries).
constexpr double kRedWeight = 0.2126;
constexpr double kGreenWeight = 0.7152;
constexpr double kBlueWeight = 0.0722;

std::array<double, kCodes> linear_table() {
  std::array<double, kCodes> table{};
  for (int code = 0; code < kCodes; ++code) {
    const double encoded = code / kMaxCode;
    table[static_cast<std::size_t>(code)] =
        encoded <= kSrgbKnee ? encoded / kSrgbLinearSlope
                             : std::pow((encoded + kSrgbOffset) / (1.0 + kSrgbOffset), kSrgbGamma);
  }
  return table;
}

const std::array<double, kCodes>& linear() {
  static const std::array<double, kCodes> table = linear_table();
  return table;
}

double relative_luminance(std::span<const std::uint8_t> rgb, std::size_t cell) {
  const std::size_t at = cell * kBytesPerPixel;
  const auto& table = linear();
  return kRedWeight * table[rgb[at]] + kGreenWeight * table[rgb[at + 1]] +
         kBlueWeight * table[rgb[at + 2]];
}

}  // namespace

std::size_t coincidence_frames(std::optional<std::int64_t> frame_duration_us) {
  if (!frame_duration_us || *frame_duration_us <= 0) return 0;
  return static_cast<std::size_t>(kFlashCoincidenceUs / *frame_duration_us);
}

FlashTransitionTracker::FlashTransitionTracker(std::size_t coincidence_frames)
    : cells_(kRasterCells), coincidence_frames_(coincidence_frames) {}

void FlashTransitionTracker::add(const dense_scan::DenseScanFrame& frame) {
  if (frame.rgb.size() != kFrameBytes) {
    throw std::invalid_argument("a dense scan frame must hold one scan raster");
  }
  if (!started_) {
    for (std::size_t cell = 0; cell < kRasterCells; ++cell) {
      const double luminance = relative_luminance(frame.rgb, cell);
      cells_[cell].lowest = luminance;
      cells_[cell].highest = luminance;
    }
    started_ = true;
    return;
  }

  for (std::size_t cell = 0; cell < kRasterCells; ++cell) {
    Cell& state = cells_[cell];
    const double luminance = relative_luminance(frame.rgb, cell);
    state.lowest = std::min(state.lowest, luminance);
    state.highest = std::max(state.highest, luminance);
    if (state.direction != 1 && luminance - state.lowest >= kFlashLuminanceChange &&
        state.lowest < kFlashDarkerLuminanceCeiling) {
      state.direction = 1;
      state.changed_at = frame.index;
      state.change = luminance - state.lowest;
      state.highest = luminance;
    } else if (state.direction != -1 && state.highest - luminance >= kFlashLuminanceChange &&
               luminance < kFlashDarkerLuminanceCeiling) {
      state.direction = -1;
      state.changed_at = frame.index;
      state.change = state.highest - luminance;
      state.lowest = luminance;
    }
  }

  int chosen_direction = 0;
  FieldCount chosen;
  for (const int direction : {1, -1}) {
    if (direction == direction_) continue;
    std::vector<int> counted(kRasterCells, 0);
    std::vector<double> change(kRasterCells, 0.0);
    for (std::size_t cell = 0; cell < kRasterCells; ++cell) {
      const Cell& state = cells_[cell];
      if (state.direction == direction &&
          frame.index - state.changed_at <= coincidence_frames_ &&
          (!any_transition_ || state.changed_at > last_transition_frame_)) {
        counted[cell] = 1;
        change[cell] = state.change;
      }
    }
    const FieldCount field = best_field(counted, change);
    if (field.cells >= kFlashFieldCells && field.cells > chosen.cells) {
      chosen = field;
      chosen_direction = direction;
    }
  }
  if (chosen_direction == 0) return;

  transitions_.push_back(FlashTransition{
      .frame_index = frame.index,
      .direction = chosen_direction,
      .luminance_change = chosen.weight / chosen.cells,
      .field_area = static_cast<double>(chosen.cells) / kFieldCells});
  direction_ = chosen_direction;
  any_transition_ = true;
  last_transition_frame_ = frame.index;
}

}  // namespace svp::vision::picture_health
