#pragma once

// Cuts and quick transitions: runs of consecutive frames that each changed by
// at least kRunMinContent, read against their surroundings (adaptive rolling
// delta) and confirmed by content or luma histogram change between the frames
// on either side (shot_detection_policy.hpp). A run longer than a transition
// is motion, read frame by frame for a cut inside it. Black frames have runs
// of their own, so a cut between two dark pictures is found; a change between
// a black frame and one that is not is left to dark_transitions.hpp.

#include "svp/vision/shot_detection/scan_history.hpp"
#include "svp/vision/shot_detection/shot_detection_policy.hpp"
#include "svp/vision/shot_detection/transition.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace svp::vision::shot_detection {

class ChangeRuns {
 public:
  ChangeRuns(const ScanHistory& history, const SourceFrameCounts& counts);

  // After each frame is added to the history.
  void frame_added();
  // After the last frame.
  void finish();

  [[nodiscard]] const std::vector<Transition>& transitions() const { return transitions_; }

 private:
  struct Run {
    std::size_t first = 0;
    std::size_t last = 0;
  };

  void evaluate(const Run& run);
  void evaluate_long(const Run& run);
  // The mean change of the adaptive window on each side of first..last.
  [[nodiscard]] double surroundings(std::size_t first, std::size_t last) const;
  void close_open_run();

  const ScanHistory& history_;
  SourceFrameCounts counts_;
  std::optional<Run> open_;
  // Closed runs waiting for the frames after them.
  std::vector<Run> waiting_;
  std::vector<Run> long_waiting_;
  std::vector<Transition> transitions_;
};

}  // namespace svp::vision::shot_detection
