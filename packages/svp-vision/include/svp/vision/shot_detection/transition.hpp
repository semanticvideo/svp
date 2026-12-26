#pragma once

// A transition between two shots as one detector family sees it, and the cut
// types of RC2 §12.2.

#include <cstddef>
#include <optional>
#include <string_view>

namespace svp::vision::shot_detection {

enum class CutType {
  hard_cut,
  fade,
  cross_dissolve,
  black,
  unknown_transition,
  source_start,
  source_end,
};

[[nodiscard]] std::string_view cut_type_name(CutType type);
[[nodiscard]] std::optional<CutType> cut_type_from_name(std::string_view name);

struct Transition {
  // Frames the transition occupies, inclusive.
  std::size_t first = 0;
  std::size_t last = 0;
  // The first frame of the incoming shot.
  std::size_t boundary = 0;
  // How the outgoing shot ends and the incoming one begins.
  CutType out = CutType::hard_cut;
  CutType in = CutType::hard_cut;
  // Content change across the transition (shot_detection_policy.hpp scale).
  double change = 0.0;
};

[[nodiscard]] constexpr bool through_black(const Transition& transition) {
  return transition.out == CutType::fade || transition.out == CutType::black ||
         transition.in == CutType::fade || transition.in == CutType::black;
}

}  // namespace svp::vision::shot_detection
