#pragma once

// A dark run no longer than a black transition (dark_transitions.hpp) is the
// middle of one cut or fade through black between the pictures on either
// side, or at the head or tail of the source part of the first or last shot.
// When another family finds a cut or blend inside it that leaves at least a
// minimum shot of it on each side, it holds dark pictures of its own, such as
// titles on black or a night scene: its entry, its exit, and those changes
// are boundaries like any other. A change nearer its edge is the transition's
// own step into or out of full black, such as the last of a fade. At the head or
// tail, the dark stretch before its first change or after its last is shorter
// than a transition and stays with the shot beside it.

#include "svp/vision/shot_detection/transition.hpp"

#include <cstddef>
#include <optional>
#include <vector>

namespace svp::vision::shot_detection {

struct ShortDarkRun {
  // Its first and last dark frames.
  std::size_t first = 0;
  std::size_t last = 0;
  // From the picture before into it; empty at the head of the source.
  std::optional<Transition> entry;
  // From it into the picture after; empty at the tail.
  std::optional<Transition> exit;
  // The whole run as one transition, between two pictures.
  std::optional<Transition> through;
};

// The transitions that stand for `runs`, given the transitions the other
// families found and the minimum shot length. Removes from `others` the
// changes inside a run that its stretch at the head or tail of the source
// keeps with the shot beside it.
[[nodiscard]] std::vector<Transition> place_short_dark_runs(const std::vector<ShortDarkRun>& runs,
                                                            std::vector<Transition>& others,
                                                            std::size_t min_shot_frames);

}  // namespace svp::vision::shot_detection
