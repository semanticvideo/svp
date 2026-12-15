#pragma once

// The "parameters" object of the face capture processor record (RC2 §18.4
// rule 4): the policy with its effective values, the tracker sampling the
// stride comes from, and the frame sizes. The builder writes it; the
// validator and the entity crop replay read the sampling plan back from it.
//
//   {"policy_id", "policy": {<face_capture_policy_values()>},
//    "tracker_sampling": {"quality", "sample_interval_us",
//                         "window_duration_us", "window_overlap_us",
//                         "duration_us"},
//    "sample_stride", "sample_interval_us",
//    "source_display": {"width", "height"}, "face_frame": {"width", "height"}}

#include "svp/vision/face_capture/face_geometry.hpp"
#include "svp/vision/face_capture/face_sampling.hpp"

#include <nlohmann/json.hpp>

#include <stdexcept>
#include <string>

namespace svp::vision::face_capture {

struct FaceCaptureParameters {
  // The tracking quality whose windows and samples were used: the build's
  // own, or the default quality when tracking is off.
  std::string tracker_quality;
  FaceSamplingPlan sampling;
  FrameSize source_display;
  FrameSize face_frame;
};

class FaceCaptureParametersError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

[[nodiscard]] nlohmann::json face_capture_parameters_to_json(
    const FaceCaptureParameters& parameters);

// Rebuilds the sampling plan and checks that everything recorded is what this
// policy gives. Throws FaceCaptureParametersError naming the member that is
// missing, mistyped, or different.
[[nodiscard]] FaceCaptureParameters face_capture_parameters_from_json(
    const nlohmann::json& value);

}  // namespace svp::vision::face_capture
