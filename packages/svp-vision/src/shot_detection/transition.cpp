#include "svp/vision/shot_detection/transition.hpp"

#include <array>
#include <utility>

namespace svp::vision::shot_detection {
namespace {

constexpr std::array<std::pair<CutType, std::string_view>, 7> kNames{{
    {CutType::hard_cut, "hard_cut"},
    {CutType::fade, "fade"},
    {CutType::cross_dissolve, "cross_dissolve"},
    {CutType::black, "black"},
    {CutType::unknown_transition, "unknown_transition"},
    {CutType::source_start, "source_start"},
    {CutType::source_end, "source_end"},
}};

}  // namespace

std::string_view cut_type_name(CutType type) {
  for (const auto& [value, name] : kNames) {
    if (value == type) return name;
  }
  return "unknown_transition";
}

std::optional<CutType> cut_type_from_name(std::string_view name) {
  for (const auto& [value, known] : kNames) {
    if (known == name) return value;
  }
  return std::nullopt;
}

}  // namespace svp::vision::shot_detection
