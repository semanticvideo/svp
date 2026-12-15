#include "svp/vision/face_capture/face_capture_parameters.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <cstdint>
#include <limits>
#include <string_view>

namespace svp::vision::face_capture {
namespace {

[[noreturn]] void reject(const std::string& reason) {
  throw FaceCaptureParametersError("face capture parameters: " + reason);
}

const nlohmann::json& object_member(const nlohmann::json& value, const char* key) {
  const auto found = value.find(key);
  if (found == value.end() || !found->is_object()) reject(std::string("no object ") + key);
  return *found;
}

std::int64_t positive_member(const nlohmann::json& value, const char* key) {
  const auto found = value.find(key);
  if (found == value.end() || !found->is_number_integer() || found->get<std::int64_t>() <= 0) {
    reject(std::string("no positive integer ") + key);
  }
  return found->get<std::int64_t>();
}

int positive_edge(const nlohmann::json& size, const char* key) {
  const std::int64_t edge = positive_member(size, key);
  if (edge > std::numeric_limits<int>::max()) reject(std::string(key) + " is too large");
  return static_cast<int>(edge);
}

FrameSize size_member(const nlohmann::json& value, const char* key) {
  const nlohmann::json& size = object_member(value, key);
  return {positive_edge(size, "width"), positive_edge(size, "height")};
}

nlohmann::json size_to_json(const FrameSize& size) {
  return {{"width", size.width}, {"height", size.height}};
}

}  // namespace

nlohmann::json face_capture_parameters_to_json(const FaceCaptureParameters& parameters) {
  const auto& tracker = parameters.sampling.tracker_sampling;
  return {{"policy_id", std::string(kFaceCapturePolicyId)},
          {"policy", face_capture_policy_values()},
          {"tracker_sampling",
           {{"quality", parameters.tracker_quality},
            {"sample_interval_us", tracker.sample_interval_us},
            {"window_duration_us", tracker.window_duration_us},
            {"window_overlap_us", tracker.window_overlap_us},
            {"duration_us", parameters.sampling.duration_us}}},
          {"sample_stride", parameters.sampling.stride},
          {"sample_interval_us", parameters.sampling.sample_interval_us},
          {"source_display", size_to_json(parameters.source_display)},
          {"face_frame", size_to_json(parameters.face_frame)}};
}

FaceCaptureParameters face_capture_parameters_from_json(const nlohmann::json& value) {
  if (!value.is_object()) reject("not an object");
  const nlohmann::json& tracker = object_member(value, "tracker_sampling");
  const auto quality = tracker.find("quality");
  if (quality == tracker.end() || !quality->is_string()) reject("no tracker quality");
  const std::string quality_name = quality->get<std::string>();
  const auto parsed_quality = parse_visual_tracking_quality(quality_name);
  if (!parsed_quality || !visual_tracking_enabled(*parsed_quality)) {
    reject("tracker quality is not low, medium, or high");
  }

  FaceCaptureParameters parameters;
  parameters.tracker_quality = quality_name;
  parameters.sampling = make_face_sampling_plan(
      positive_member(tracker, "duration_us"),
      visual_entity_sampling_options(visual_tracking_quality_policy(*parsed_quality)));
  parameters.source_display = size_member(value, "source_display");
  parameters.face_frame = face_frame_size(parameters.source_display);

  // Everything else follows from the values above and the policy.
  const nlohmann::json expected = face_capture_parameters_to_json(parameters);
  for (const auto& [key, member] : expected.items()) {
    if (!value.contains(key) || value.at(key) != member) {
      reject(key + " is not what the policy gives");
    }
  }
  return parameters;
}

}  // namespace svp::vision::face_capture
