#include "svp/vision/shot_detection/short_dark_runs.hpp"

#include <algorithm>

namespace svp::vision::shot_detection {

std::vector<Transition> place_short_dark_runs(const std::vector<ShortDarkRun>& runs,
                                              std::vector<Transition>& others,
                                              std::size_t min_shot_frames) {
  std::vector<Transition> placed;
  std::vector<bool> kept_with_neighbour(others.size(), false);
  for (const ShortDarkRun& run : runs) {
    // A change counts when it leaves at least a minimum shot of the run on
    // each side; one nearer an edge is the transition's own last step into
    // full black or first step out of it.
    std::vector<std::size_t> inside;
    for (std::size_t i = 0; i < others.size(); ++i) {
      if (others[i].boundary >= run.first + min_shot_frames &&
          others[i].boundary + min_shot_frames <= run.last + 1) {
        inside.push_back(i);
      }
    }
    if (inside.empty()) {
      if (run.through) placed.push_back(*run.through);
      continue;
    }
    const auto by_boundary = [&others](std::size_t left, std::size_t right) {
      return others[left].boundary < others[right].boundary;
    };
    const auto [earliest, latest] = std::minmax_element(inside.begin(), inside.end(), by_boundary);
    if (!run.entry) kept_with_neighbour[*earliest] = true;
    if (!run.exit) kept_with_neighbour[*latest] = true;
    if (run.entry) placed.push_back(*run.entry);
    if (run.exit) placed.push_back(*run.exit);
  }
  std::vector<Transition> remaining;
  for (std::size_t i = 0; i < others.size(); ++i) {
    if (!kept_with_neighbour[i]) remaining.push_back(others[i]);
  }
  others = std::move(remaining);
  return placed;
}

}  // namespace svp::vision::shot_detection
