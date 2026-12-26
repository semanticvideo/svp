#pragma once

// Fades and cuts through black: runs of dark frames (RGB intensity
// thresholding) between two pictures, with the steady darkening before them
// and brightening after them that make a fade (shot_detection_policy.hpp). A
// dark run longer than a transition is a shot of its own, between a transition
// into it and one out of it; at the head or tail of the source it has only the
// one. A shorter dark run is kept apart, with the transitions into and out of
// it, until the changes inside it are known (short_dark_runs.hpp). Changes
// inside a dark run are cuts and blends (change_runs.hpp, blend_windows.hpp).

#include "svp/vision/shot_detection/scan_history.hpp"
#include "svp/vision/shot_detection/short_dark_runs.hpp"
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

  // The transitions of dark runs longer than a black transition.
  [[nodiscard]] const std::vector<Transition>& transitions() const { return transitions_; }
  [[nodiscard]] const std::vector<ShortDarkRun>& short_runs() const { return short_runs_; }

 private:
  // A dark run, and how the picture before it went into it.
  struct DarkRun {
    std::size_t first = 0;
    std::size_t last = 0;
    // The head of the source: no picture before it.
    bool at_head = false;
    std::size_t fade_out_first = 0;
    CutType out = CutType::black;
    // The frame before the transition and the run's first frame, kept for
    // their content change.
    KeptFrame before;
    KeptFrame first_dark;
  };

  void start_run(std::size_t frame);
  void end_brightening();
  [[nodiscard]] bool long_run(const DarkRun& run) const;
  // The transition from the picture into a run, at its first frame.
  [[nodiscard]] Transition entry(const DarkRun& run) const;

  const ScanHistory& history_;
  SourceFrameCounts counts_;
  std::size_t longest_fade_ = 0;
  std::optional<DarkRun> run_;
  bool in_run_ = false;
  // The last frame of the brightening after the current run so far.
  std::size_t fade_in_last_ = 0;
  std::vector<Transition> transitions_;
  std::vector<ShortDarkRun> short_runs_;
};

}  // namespace svp::vision::shot_detection
