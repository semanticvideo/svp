#include "svp/vision/picture_health/flash_transitions.hpp"

#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/picture_health/picture_health_policy.hpp"
#include "svp/vision/picture_health/visual_field.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <optional>
#include <stdexcept>
#include <vector>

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
    : cells_(kRasterCells),
      placements_(kFieldPlacements),
      coincidence_frames_(coincidence_frames) {}

void FlashTransitionTracker::add(const dense_scan::DenseScanFrame& frame) {
  if (frame.rgb.size() != kFrameBytes) {
    throw std::invalid_argument("a dense scan frame must hold one scan raster");
  }
  std::vector<double> luminances(kRasterCells);
  for (std::size_t cell = 0; cell < kRasterCells; ++cell) {
    luminances[cell] = relative_luminance(frame.rgb, cell);
  }
  // Only cell sums of luminance are read from these; the mask is empty.
  static const std::vector<int> kNoCells(kRasterCells, 0);
  const FieldSums field_luminance(kNoCells, luminances);
  const auto field_mean = [&](std::size_t placement) {
    return field_luminance.weight(placement) / kFieldCells;
  };
  if (!started_) {
    for (std::size_t cell = 0; cell < kRasterCells; ++cell) {
      cells_[cell].lowest = luminances[cell];
      cells_[cell].highest = luminances[cell];
    }
    for (std::size_t index = 0; index < kFieldPlacements; ++index) {
      placements_[index].lowest = field_mean(index);
      placements_[index].highest = field_mean(index);
    }
    started_ = true;
    return;
  }

  for (std::size_t cell = 0; cell < kRasterCells; ++cell) {
    Cell& state = cells_[cell];
    const double luminance = luminances[cell];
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

  // Field sums of the cells that changed `age` frames ago and still hold
  // each direction, for every age a cell may count at.
  const std::size_t ages = std::min(coincidence_frames_, frame.index) + 1;
  std::vector<std::optional<FieldSums>> rising(ages);
  std::vector<std::optional<FieldSums>> falling(ages);
  for (std::size_t age = 0; age < ages; ++age) {
    const std::size_t changed_at = frame.index - age;
    for (const int direction : {1, -1}) {
      std::vector<int> marked(kRasterCells, 0);
      std::vector<double> change(kRasterCells, 0.0);
      bool any = false;
      for (std::size_t cell = 0; cell < kRasterCells; ++cell) {
        const Cell& state = cells_[cell];
        if (state.direction == direction && state.changed_at == changed_at) {
          marked[cell] = 1;
          change[cell] = state.change;
          any = true;
        }
      }
      if (any) (direction == 1 ? rising : falling)[age].emplace(marked, change);
    }
  }

  FlashTransition found{.frame_index = frame.index};
  for (std::size_t index = 0; index < kFieldPlacements; ++index) {
    Placement& placement = placements_[index];
    const double mean = field_mean(index);
    placement.lowest = std::min(placement.lowest, mean);
    placement.highest = std::max(placement.highest, mean);
    int chosen_direction = 0;
    int chosen_cells = 0;
    double chosen_change = 0.0;
    for (const int direction : {1, -1}) {
      if (direction == placement.direction) continue;
      const auto& sums = direction == 1 ? rising : falling;
      int cells = 0;
      double change = 0.0;
      for (std::size_t age = 0; age < ages; ++age) {
        if (!sums[age]) continue;
        if (placement.last_transition && frame.index - age <= *placement.last_transition) break;
        const int counted = sums[age]->cells(index);
        if (counted == 0) continue;
        cells += counted;
        change += sums[age]->weight(index);
      }
      if (cells < kFlashFieldCells || cells <= chosen_cells) continue;
      // The field's mean luminance follows the cells' rule: it has moved
      // from its extreme since the field's last transition the other way.
      const double moved = direction == 1 ? mean - placement.lowest : placement.highest - mean;
      if (moved >= kFlashFieldMeanChange) {
        chosen_direction = direction;
        chosen_cells = cells;
        chosen_change = change;
      }
    }
    if (chosen_direction == 0) continue;
    if (chosen_direction == 1) {
      placement.highest = mean;
    } else {
      placement.lowest = mean;
    }
    placement.direction = chosen_direction;
    placement.last_transition = frame.index;
    found.fields.push_back(FieldTransition{
        .placement = static_cast<std::uint16_t>(index),
        .cells = static_cast<std::uint8_t>(chosen_cells),
        .luminance_change = static_cast<float>(chosen_change / chosen_cells)});
  }
  if (!found.fields.empty()) transitions_.push_back(std::move(found));
}

}  // namespace svp::vision::picture_health
