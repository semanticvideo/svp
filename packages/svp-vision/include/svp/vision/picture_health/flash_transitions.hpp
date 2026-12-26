#pragma once

// Luminance transitions under WCAG 2.3.1's general flash rule, found frame by
// frame on the dense scan raster.
//
// Each raster cell carries its relative luminance (WCAG: linearised sRGB,
// 0.2126 R + 0.7152 G + 0.0722 B) and follows it with hysteresis: it rises
// once its luminance is kFlashLuminanceChange above the lowest value since it
// last fell, with that lowest value below kFlashDarkerLuminanceCeiling, and
// falls once its luminance is kFlashLuminanceChange below the highest value
// since it last rose, now below the ceiling. A change spread over several
// frames therefore counts as soon as its total reaches the threshold.
//
// The picture makes a transition when, within one 10-degree visual field
// (visual_field.hpp), at least kFlashFieldCells cells have changed in the
// same direction since the picture's own last transition and still hold that
// direction, each within the last coincidence_frames() frames. That frame
// count is kFlashCoincidenceUs in whole nominal frame durations of the
// stream, so at a constant frame rate no counted change is older than
// kFlashCoincidenceUs; at a variable frame rate the age follows the nominal
// rate, not each frame's time. Picture transitions alternate direction, so
// each pair is one flash.
//
// What can be missed: a flash covering no more than a quarter of a visual
// field or within one raster cell, a flash whose light and dark states last
// less than one decoded frame each, and a change that takes longer than the
// coincidence frames to cover a field.

#include "svp/vision/dense_scan/dense_frame_scan.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace svp::vision::picture_health {

struct FlashTransition {
  std::size_t frame_index = 0;
  // +1 brighter, -1 darker.
  int direction = 0;
  // Mean luminance change of the counted cells in the field that counted most
  // of them, in relative luminance (0..1).
  double luminance_change = 0.0;
  // The counted cells' share of that field, 0..1.
  double field_area = 0.0;
};

// The whole frames of `frame_duration_us` that fit in kFlashCoincidenceUs: a
// cell counts when it changed at most this many frames ago. Zero, so that
// only changes in the same frame count, when the frame duration is unknown
// or longer than kFlashCoincidenceUs.
[[nodiscard]] std::size_t coincidence_frames(std::optional<std::int64_t> frame_duration_us);

class FlashTransitionTracker {
 public:
  explicit FlashTransitionTracker(std::size_t coincidence_frames);

  // Reads the next frame of the scan.
  void add(const dense_scan::DenseScanFrame& frame);

  [[nodiscard]] const std::vector<FlashTransition>& transitions() const {
    return transitions_;
  }

 private:
  struct Cell {
    double lowest = 0.0;
    double highest = 0.0;
    int direction = 0;
    // Frame of the cell's last transition and the luminance it changed by.
    std::size_t changed_at = 0;
    double change = 0.0;
  };

  std::vector<Cell> cells_;
  std::size_t coincidence_frames_ = 0;
  bool started_ = false;
  int direction_ = 0;
  // Cells count toward the picture's next transition only when they changed
  // after its last one.
  bool any_transition_ = false;
  std::size_t last_transition_frame_ = 0;
  std::vector<FlashTransition> transitions_;
};

}  // namespace svp::vision::picture_health
