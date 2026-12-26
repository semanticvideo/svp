#include "svp/vision/shot_detection/shot_boundaries.hpp"

#include <algorithm>

namespace svp::vision::shot_detection {
namespace {

Transition name_group(const std::vector<Transition>& group) {
  for (const Transition& transition : group) {
    if (through_black(transition)) return transition;
  }
  Transition largest = group.front();
  bool one_type = true;
  for (const Transition& transition : group) {
    if (transition.change > largest.change) largest = transition;
    if (transition.out != group.front().out) one_type = false;
  }
  if (!one_type) largest.out = largest.in = CutType::unknown_transition;
  return largest;
}

}  // namespace

std::vector<Transition> resolve_boundaries(std::vector<Transition> transitions,
                                           std::size_t min_shot_frames,
                                           std::size_t frame_count) {
  std::stable_sort(transitions.begin(), transitions.end(),
                   [](const Transition& left, const Transition& right) {
                     return left.boundary < right.boundary;
                   });
  std::vector<std::vector<Transition>> groups;
  std::size_t group_last = 0;
  for (const Transition& transition : transitions) {
    const bool joins = !groups.empty() &&
                       (transition.boundary - groups.back().back().boundary < min_shot_frames ||
                        transition.first <= group_last);
    if (joins) {
      groups.back().push_back(transition);
      group_last = std::max(group_last, transition.last);
    } else {
      groups.push_back({transition});
      group_last = transition.last;
    }
  }

  std::vector<Transition> boundaries;
  std::size_t previous = 0;
  for (const std::vector<Transition>& group : groups) {
    const Transition named = name_group(group);
    if (named.boundary - previous < min_shot_frames) continue;
    boundaries.push_back(named);
    previous = named.boundary;
  }
  while (!boundaries.empty() && frame_count - boundaries.back().boundary < min_shot_frames) {
    boundaries.pop_back();
  }
  return boundaries;
}

}  // namespace svp::vision::shot_detection
