#pragma once

// Which tracking window emits each sampled time, and the tracker's record of
// it.
//
// The fold assembles the windows that tracked, in window order. A window
// emits only the regions sampled strictly after the end of the previous
// assembled window; before the first assembled window, every sample time is
// emitted. The fold and the window assembler apply that rule through this
// file, and the tracker records the plan's duration and the ascending indices
// of the assembled windows under parameters.window_ownership. With the
// recorded visual_entity_sampling options, that record rebuilds the plan and
// recovers the window and output ordinal that emitted any region, which the
// entity primary crop replay decodes again.

#include "svp/vision/visual_entity_sampling.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace svp::vision {

// The tracker parameter keys of the record and of the sampling options it
// is read with.
inline constexpr std::string_view kVisualEntityWindowOwnershipKey = "window_ownership";
inline constexpr std::string_view kVisualEntitySamplingKey = "visual_entity_sampling";

// The emission bound before any window is assembled: below every sample time.
inline constexpr std::int64_t kVisualEntityEmitBeforeFirstWindowUs = -1;

// Whether a window assembled after the bound `emit_after_us` emits a region
// sampled at `timestamp_us`.
[[nodiscard]] constexpr bool visual_entity_window_emits(std::int64_t timestamp_us,
                                                        std::int64_t emit_after_us) noexcept {
  return timestamp_us > emit_after_us;
}

// The emission bound once `window` is assembled: its end.
[[nodiscard]] constexpr std::int64_t visual_entity_emit_after_window(
    const VisualEntitySamplingWindow& window) noexcept {
  return window.end_us;
}

// The parameters.window_ownership value the fold records.
[[nodiscard]] nlohmann::json visual_entity_window_ownership_record(
    std::int64_t duration_us, std::span<const std::size_t> assembled_window_indices);

struct VisualEntityWindowOwnership {
  // The plan rebuilt from the recorded duration and sampling options.
  std::vector<VisualEntitySamplingWindow> windows;
  // Ascending, each inside the plan.
  std::vector<std::size_t> assembled_window_indices;
};

// A recorded ownership that cannot be read: a missing or non-integer field,
// or a window outside the plan or out of order.
class VisualEntityWindowOwnershipError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// The ownership a tracker processor's `parameters` record; nullopt when they
// carry no window_ownership, or one that assembled no window and so has no
// sampling options. Throws VisualEntityWindowOwnershipError when the record
// or its sampling options are malformed.
[[nodiscard]] std::optional<VisualEntityWindowOwnership> read_visual_entity_window_ownership(
    const nlohmann::json& parameters);

struct VisualEntityRegionOwner {
  std::size_t window_index = 0;
  // The region's position among the window's sample times, which is its
  // position among the window's decoded outputs.
  std::size_t output_ordinal = 0;

  bool operator==(const VisualEntityRegionOwner&) const = default;
};

// The assembled window that emitted the region sampled at `timestamp_us`;
// nullopt when no assembled window did.
[[nodiscard]] std::optional<VisualEntityRegionOwner> visual_entity_region_owner(
    const VisualEntityWindowOwnership& ownership, std::int64_t timestamp_us);

}  // namespace svp::vision
