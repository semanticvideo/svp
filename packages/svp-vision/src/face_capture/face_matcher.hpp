#pragma once

#include "svp/vision/face_capture/face_frame_analysis.hpp"

#include <opencv2/core.hpp>
#include <optional>
#include <vector>

namespace svp::vision::face_capture {

// The face turned upright and scaled so that its five points lie where SFace
// expects them, as an RGB picture of SFace's input size; nullopt when the
// points fit no such placement.
[[nodiscard]] std::optional<cv::Mat> line_up_face(const FaceFrameView& frame,
                                                  const FaceLandmarks& landmarks);

// SFace's vector of a lined-up face, at unit length. Throws FaceCaptureError
// when the model fails.
[[nodiscard]] std::vector<float> describe_face(const FaceModel& matcher, const cv::Mat& lined_up);

}  // namespace svp::vision::face_capture
