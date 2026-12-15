#include "face_capture/detection_check.hpp"

#include "svp/package/entity_primary_crop_policy.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_record_names.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

void finding(const FaceCheck& check, const DetectionRecord& detection, std::string cause) {
  check.record(kCodeFaceAppearanceRecord, policy::kFaceDetectionsEntry, detection.line,
               std::move(cause), detection.id);
}

std::optional<policy::FrameSize> analysis_raster(const nlohmann::json& frame) {
  const auto width = json_integer_field(frame, "analysis_width");
  const auto height = json_integer_field(frame, "analysis_height");
  constexpr std::int64_t kLargest = std::numeric_limits<int>::max();
  if (!width || !height || *width <= 0 || *height <= 0 || *width > kLargest ||
      *height > kLargest) {
    return std::nullopt;
  }
  return policy::FrameSize{static_cast<int>(*width), static_cast<int>(*height)};
}

void check_boxes(const FaceCheck& check, const DetectionRecord& detection,
                 const nlohmann::json& frame, const policy::FaceCaptureParameters* parameters) {
  const auto raster = analysis_raster(frame);
  if (!raster.has_value()) {
    finding(check, detection, "face detection's frame has no analysis raster");
    return;
  }
  if (!has_area(detection.box_px) || !has_area(detection.box_norm) ||
      detection.box_px[2] > raster->width || detection.box_px[3] > raster->height) {
    finding(check, detection, "face detection's box is empty or leaves the analysis raster");
    return;
  }
  if (parameters == nullptr) return;
  if (!matches_raster_box(detection.box_px, detection.box_norm, parameters->face_frame, *raster)) {
    finding(check, detection, "face detection's box_px is not its box_norm on the analysis raster");
  }
  if (!tall_enough(detection.box_norm, parameters->face_frame, parameters->source_display)) {
    finding(check, detection, "face detection is smaller than the policy's minimum face height");
  }
}

void check_frame(const FaceCheck& check, const DetectionRecord& detection,
                 const policy::FaceCaptureParameters* parameters) {
  const auto* frame =
      check.layers.layer(svp::package::kFramesEntry, "id").find(detection.frame_id);
  if (frame == nullptr) {
    finding(check, detection, "face detection names no frame");
    return;
  }
  if (json_integer_field(frame->value, "pts_us") != detection.sample_time_us) {
    finding(check, detection, "face detection's sample_time_us is not its frame's time");
  }
  check_boxes(check, detection, frame->value, parameters);
}

// The detections of one appearance are in time order on neighboring planned
// samples, every one of them examined.
void check_samples(const FaceCheck& check, const AppearanceRecord& appearance,
                   const policy::FaceCaptureParameters* parameters,
                   const SampleCoverage* coverage) {
  const DetectionRecord* previous = nullptr;
  std::optional<std::size_t> previous_sample;
  for (const DetectionRecord& detection : appearance.detections) {
    if (previous != nullptr && detection.sample_time_us <= previous->sample_time_us) {
      finding(check, detection, "face detections of one appearance are not in time order");
    }
    std::optional<std::size_t> sample;
    if (parameters != nullptr) {
      sample = policy::find_face_sample(parameters->sampling, detection.sample_time_us);
      if (!sample.has_value()) {
        finding(check, detection, "face detection is not at a planned sample");
      } else if (coverage != nullptr && !coverage->examined(*sample)) {
        finding(check, detection, "face detection lies in an uncovered span");
      }
      if (previous_sample && sample && *sample > *previous_sample + 1 &&
          appearance.unreadable_detections == 0) {
        finding(check, detection,
                "face detections of one appearance are not on neighboring samples");
      }
    }
    if (parameters != nullptr && previous != nullptr && has_area(previous->box_norm) &&
        has_area(detection.box_norm) && appearance.unreadable_detections == 0 &&
        !may_link(previous->box_norm, detection.box_norm, parameters->face_frame)) {
      finding(check, detection,
              "face detection moved or changed size more than the policy links");
    }
    previous = &detection;
    previous_sample = sample;
  }
}

// The limits on the detections of one sample. A sample over the cap is
// reported for that alone, which bounds the pairs that are compared.
void check_sample_limits(const FaceCheck& check,
                         const std::vector<const DetectionRecord*>& detections,
                         const policy::FaceCaptureParameters* parameters) {
  if (detections.size() > policy::kMaxDetectionsPerFrame) {
    finding(check, *detections.front(),
            "a frame has more face detections than the policy's max_detections_per_frame");
    return;
  }
  if (parameters == nullptr) return;
  for (std::size_t later = 1; later < detections.size(); ++later) {
    if (!has_area(detections[later]->box_norm)) continue;
    for (std::size_t earlier = 0; earlier < later; ++earlier) {
      if (has_area(detections[earlier]->box_norm) &&
          is_duplicate(detections[earlier]->box_norm, detections[later]->box_norm,
                       parameters->face_frame)) {
        finding(check, *detections[later],
                "face detection overlaps another one of its frame, which the policy keeps as one "
                "face");
        break;
      }
    }
  }
}

}  // namespace

void check_detections(const FaceCheck& check, std::span<const AppearanceRecord> appearances,
                      const policy::FaceCaptureParameters* parameters,
                      const SampleCoverage* coverage) {
  std::map<std::int64_t, std::vector<const DetectionRecord*>> by_sample;
  for (const AppearanceRecord& appearance : appearances) {
    for (const DetectionRecord& detection : appearance.detections) {
      check_frame(check, detection, parameters);
      // Confidence is compared as recorded: rounding keeps it on its side of
      // a limit that has no more than six decimals.
      if (detection.confidence < policy::kMinConfidence) {
        finding(check, detection, "face detection is below the policy's min_confidence");
      }
      by_sample[detection.sample_time_us].push_back(&detection);
    }
    check_samples(check, appearance, parameters, coverage);
  }
  for (const auto& [time_us, detections] : by_sample) {
    check_sample_limits(check, detections, parameters);
  }
}

}  // namespace svp::validation::face_capture
