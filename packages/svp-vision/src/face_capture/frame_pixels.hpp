#pragma once

#include "svp/vision/face_capture/face_frame_analysis.hpp"

#include <opencv2/core.hpp>

namespace svp::vision::face_capture {

// The frame's own pixels as an OpenCV image, without a copy. Read only:
// OpenCV has no image type for constant data.
[[nodiscard]] inline cv::Mat frame_pixels(const FaceFrameView& frame) {
  return cv::Mat(frame.size.height, frame.size.width, CV_8UC3,
                 const_cast<std::uint8_t*>(frame.rgb.data()));
}

}  // namespace svp::vision::face_capture
