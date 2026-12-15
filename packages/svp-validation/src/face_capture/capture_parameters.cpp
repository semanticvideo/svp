#include "face_capture/capture_parameters.hpp"

#include "svp/media/canonical_raster.hpp"
#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/vision/visual_tracking_quality.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <stdexcept>
#include <string>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

// Whether the recorded duration would give more samples than the validator
// rebuilds. Parameters without a duration or a quality are left to
// face_capture_parameters_from_json, which rejects them before it plans.
bool plan_is_too_long(const nlohmann::json& parameters) {
  const auto tracker = parameters.find("tracker_sampling");
  if (tracker == parameters.end()) return false;
  const auto duration_us = json_integer_field(*tracker, "duration_us");
  const auto quality = svp::vision::parse_visual_tracking_quality(
      json_string_field(*tracker, "quality").value_or(""));
  if (!duration_us.has_value() || !quality.has_value() ||
      !svp::vision::visual_tracking_enabled(*quality)) {
    return false;
  }
  return *duration_us / svp::vision::visual_tracking_quality_policy(*quality).sample_interval_us >
         kMaxReplayedTrackerSamples;
}

std::optional<std::int32_t> edge_field(const nlohmann::json& frame, std::string_view key) {
  const auto edge = json_integer_field(frame, key);
  if (!edge.has_value() || *edge <= 0 || *edge > std::numeric_limits<std::int32_t>::max()) {
    return std::nullopt;
  }
  return static_cast<std::int32_t>(*edge);
}

// "16:15" as its two positive numbers.
std::optional<std::pair<std::int32_t, std::int32_t>> ratio_field(const nlohmann::json& frame,
                                                                 std::string_view key) {
  const auto text = json_string_field(frame, key);
  if (!text.has_value()) return std::nullopt;
  std::pair<std::int32_t, std::int32_t> ratio;
  const char* const end = text->data() + text->size();
  const auto width = std::from_chars(text->data(), end, ratio.first);
  if (width.ec != std::errc{} || width.ptr == end || *width.ptr != ':') return std::nullopt;
  const auto height = std::from_chars(width.ptr + 1, end, ratio.second);
  if (height.ec != std::errc{} || height.ptr != end || ratio.first <= 0 || ratio.second <= 0) {
    return std::nullopt;
  }
  return ratio;
}

// The source's displayed size as a frame record gives it (RC2 §12.1): its
// upright size and the shape of its pixels.
std::optional<policy::FrameSize> displayed_size(const nlohmann::json& frame) {
  const auto width = edge_field(frame, "display_width");
  const auto height = edge_field(frame, "display_height");
  const auto pixel = ratio_field(frame, "pixel_aspect_ratio");
  if (!width || !height || !pixel) return std::nullopt;
  return policy::source_display_size(
      {.oriented_width = *width,
       .oriented_height = *height,
       .display_width_units = static_cast<std::int64_t>(*width) * pixel->first,
       .display_height_units = static_cast<std::int64_t>(*height) * pixel->second,
       .display_aspect_ratio = {}});
}

// Every frame record repeats the source's size, so the first one states it.
bool matches_frames(const FaceCheck& check, const policy::FrameSize& source_display) {
  const auto& frames = check.layers.layer(svp::package::kFramesEntry, "id").records;
  return !frames.empty() && displayed_size(frames.front().value) == source_display;
}

// Shots cover the whole video (RC2 §23 rule 19), so the last one ends with
// it.
bool matches_shots(const FaceCheck& check, std::int64_t duration_us) {
  std::int64_t end_us = 0;
  for (const auto& shot : check.layers.layer(kShotsEntry, "id").records) {
    end_us = std::max(end_us, json_integer_field(shot.value, "end_us").value_or(0));
  }
  return end_us == duration_us;
}

}  // namespace

std::optional<policy::FaceCaptureParameters> read_capture_parameters(
    const FaceCheck& check, const JsonLineRecord& processor) {
  const auto finding = [&](std::string cause, std::string subject = {}) {
    check.record(kCodeFaceCaptureState, svp::package::kProcessorsEntry, processor.line,
                 std::move(cause), std::move(subject));
  };
  const auto found = processor.value.find("parameters");
  if (found == processor.value.end() || !found->is_object()) {
    finding("the face capture processor record has no parameters");
    return std::nullopt;
  }
  if (plan_is_too_long(*found)) {
    finding("the face capture processor record plans more samples than the validator replays");
    return std::nullopt;
  }
  std::optional<policy::FaceCaptureParameters> parameters;
  try {
    parameters = policy::face_capture_parameters_from_json(*found);
  } catch (const policy::FaceCaptureParametersError& error) {
    finding("the face capture processor record does not hold the recorded policy", error.what());
    return std::nullopt;
  } catch (const std::invalid_argument& error) {
    finding("the face capture processor record does not hold the recorded policy", error.what());
    return std::nullopt;
  }
  if (!matches_frames(check, parameters->source_display)) {
    finding("the face capture source_display is not the displayed size of the frame records");
  }
  if (!matches_shots(check, parameters->sampling.duration_us)) {
    finding("the face capture duration is not that of the video the shots cover");
  }
  return parameters;
}

}  // namespace svp::validation::face_capture
