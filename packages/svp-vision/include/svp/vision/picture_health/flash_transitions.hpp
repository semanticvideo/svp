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
// Each placement of the 10-degree visual field (visual_field.hpp) follows its
// own area of the picture: it makes a transition when at least
// kFlashFieldCells of its cells have changed in the same direction, the
// opposite of its own last transition, since that transition, and still hold
// that direction, each within the last coincidence_frames() frames, and the
// field's mean luminance has moved that way by at least
// kFlashFieldMeanChange from its extreme since the field's last transition
// the other way: the cells' own rule, applied to the field as a whole, so
// that whether the field changed does not depend on how many frames the
// change was spread over. The coincidence frame count is kFlashCoincidenceUs
// in whole nominal frame durations of the stream, so at a constant frame rate
// no counted change is older than kFlashCoincidenceUs; at a variable frame
// rate the age follows the nominal rate, not each frame's time. A placement's transitions alternate
// direction, so each pair is one flash of that area. Following each area on
// its own, and asking the area as a whole to change, keeps motion from
// counting as flashing: an object moving across the picture darkens and
// brightens different areas in turn, and a pan over a detailed picture
// darkens some cells of an area while it brightens others, while a flash
// darkens and brightens the same area.
//
// What can be missed: a flash covering no more than a quarter of a visual
// field or within one raster cell, a flash whose light and dark states last
// less than one decoded frame each, and a change that takes longer than the
// coincidence frames to cover a field.

#include "svp/vision/dense_scan/dense_frame_scan.hpp"
#include "svp/vision/picture_health/visual_field.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace svp::vision::picture_health {

// One field placement's transition.
struct FieldTransition {
  // visual_field.hpp numbering.
  std::uint16_t placement = 0;
  // Counted cells, at most kFieldCells.
  std::uint8_t cells = 0;
  // Mean luminance change of the counted cells, in relative luminance (0..1).
  float luminance_change = 0.0F;
};
static_assert(kFieldPlacements <= UINT16_MAX + 1 && kFieldCells <= UINT8_MAX);

// A frame at which at least one field placement made a transition. Memory
// grows with the number of field transitions, a few bytes each.
struct FlashTransition {
  std::size_t frame_index = 0;
  // Ordered by placement.
  std::vector<FieldTransition> fields;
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
  struct Placement {
    // The field's mean luminance extremes, followed as a cell's are.
    double lowest = 0.0;
    double highest = 0.0;
    int direction = 0;
    // Cells count toward the placement's next transition only when they
    // changed after its last one.
    std::optional<std::size_t> last_transition;
  };

  std::vector<Cell> cells_;
  std::vector<Placement> placements_;
  std::size_t coincidence_frames_ = 0;
  bool started_ = false;
  std::vector<FlashTransition> transitions_;
};

}  // namespace svp::vision::picture_health
