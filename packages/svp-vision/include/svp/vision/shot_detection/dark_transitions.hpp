#pragma once

// Fades and cuts through black: runs of dark frames (RGB intensity
// thresholding) between two pictures, with the steady darkening before them
// and brightening after them that make a fade (shot_detection_policy.hpp). A
// dark run at the head or tail of the source is part of the first or last
// shot, not a transition. A dark run longer than a transition is a shot of its
// own, between a transition into it and one out of it.

#include "svp/vision/shot_detection/scan_history.hpp"
#include "svp/vision/shot_detection/shot_detection_policy.hpp"
#include "svp/vision/shot_detection/transition.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace svp::vision::shot_detection {

class DarkTransitions {
 public:
  DarkTransitions(const ScanHistory& history, const SourceFrameCounts& counts);

  void frame_added();
  void finish();

  [[nodiscard]] const std::vector<Transition>& transitions() const { return transitions_; }

 private:
  // A dark run after a picture, and how the picture went into it.
  struct DarkRun {
    std::size_t first = 0;
    std::size_t last = 0;
    std::size_t fade_out_first = 0;
    CutType out = CutType::black;
    // The frame before the transition and the run's first frame, kept for
    // their content change.
    KeptFrame before;
    KeptFrame first_dark;
  };

  void start_run(std::size_t frame);
  void end_brightening();

  const ScanHistory& history_;
  SourceFrameCounts counts_;
  // Fades are measured over frames the history still keeps.
  std::size_t longest_fade_ = 0;
  bool in_head_run_ = false;
  std::optional<DarkRun> run_;
  bool in_run_ = false;
  // The last frame of the brightening after the current run so far.
  std::size_t fade_in_last_ = 0;
  std::vector<Transition> transitions_;
};

}  // namespace svp::vision::shot_detection
