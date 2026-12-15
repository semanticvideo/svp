#include "svp/vision/visual_entity_window_ownership.hpp"

#include <algorithm>
#include <string>

namespace svp::vision {
namespace {

constexpr const char* kDurationKey = "duration_us";
constexpr const char* kAssembledWindowsKey = "succeeded_window_indices";

std::int64_t required_integer(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  if (found == object.end() || !found->is_number_integer()) {
    throw VisualEntityWindowOwnershipError(std::string("tracker window ownership has no integer ") +
                                           key);
  }
  return found->get<std::int64_t>();
}

}  // namespace

nlohmann::json visual_entity_window_ownership_record(
    std::int64_t duration_us, std::span<const std::size_t> assembled_window_indices) {
  return {{kDurationKey, duration_us},
          {kAssembledWindowsKey,
           std::vector<std::size_t>(assembled_window_indices.begin(),
                                    assembled_window_indices.end())}};
}

std::optional<VisualEntityWindowOwnership> read_visual_entity_window_ownership(
    const nlohmann::json& parameters) {
  if (!parameters.is_object()) return std::nullopt;
  const auto ownership = parameters.find(std::string(kVisualEntityWindowOwnershipKey));
  if (ownership == parameters.end()) return std::nullopt;
  if (!ownership->is_object()) {
    throw VisualEntityWindowOwnershipError("tracker window ownership is not an object");
  }
  const auto sampling = parameters.find(std::string(kVisualEntitySamplingKey));
  if (sampling == parameters.end()) {
    // The fold adds the sampling options with each tracked window, so a
    // tracker whose windows all failed records none. It owns no region.
    const auto indices = ownership->find(kAssembledWindowsKey);
    if (indices == ownership->end() || !indices->is_array()) {
      throw VisualEntityWindowOwnershipError("tracker window ownership lists no assembled windows");
    }
    if (indices->empty()) return std::nullopt;
    throw VisualEntityWindowOwnershipError(
        "tracker window ownership names assembled windows but has no sampling options");
  }
  if (!sampling->is_object()) {
    throw VisualEntityWindowOwnershipError("tracker sampling options are not an object");
  }
  const VisualEntitySamplingOptions options{
      .sample_interval_us = required_integer(*sampling, "sample_interval_us"),
      .window_duration_us = required_integer(*sampling, "window_duration_us"),
      .window_overlap_us = required_integer(*sampling, "window_overlap_us")};
  VisualEntityWindowOwnership result{
      .windows = make_visual_entity_sampling_plan(required_integer(*ownership, kDurationKey),
                                                  options),
      .assembled_window_indices = {}};
  const auto indices = ownership->find(kAssembledWindowsKey);
  if (indices == ownership->end() || !indices->is_array()) {
    throw VisualEntityWindowOwnershipError("tracker window ownership lists no assembled windows");
  }
  for (const auto& index : *indices) {
    if (!index.is_number_unsigned() || index.get<std::size_t>() >= result.windows.size() ||
        (!result.assembled_window_indices.empty() &&
         index.get<std::size_t>() <= result.assembled_window_indices.back())) {
      throw VisualEntityWindowOwnershipError(
          "tracker window ownership names a window outside its plan or out of order");
    }
    result.assembled_window_indices.push_back(index.get<std::size_t>());
  }
  return result;
}

std::optional<VisualEntityRegionOwner> visual_entity_region_owner(
    const VisualEntityWindowOwnership& ownership, std::int64_t timestamp_us) {
  std::int64_t emit_after_us = kVisualEntityEmitBeforeFirstWindowUs;
  for (const std::size_t index : ownership.assembled_window_indices) {
    const auto& window = ownership.windows[index];
    if (visual_entity_window_emits(timestamp_us, emit_after_us)) {
      const auto found =
          std::find(window.timestamps_us.begin(), window.timestamps_us.end(), timestamp_us);
      if (found != window.timestamps_us.end()) {
        return VisualEntityRegionOwner{
            .window_index = index,
            .output_ordinal = static_cast<std::size_t>(found - window.timestamps_us.begin())};
      }
    }
    emit_after_us = visual_entity_emit_after_window(window);
  }
  return std::nullopt;
}

}  // namespace svp::vision
