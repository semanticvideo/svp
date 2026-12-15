#include "face_finder.hpp"

#include "frame_pixels.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <exception>
#include <opencv2/imgproc.hpp>
#include <string>

namespace svp::vision::face_capture {
namespace {

constexpr char kInputName[] = "input";
constexpr int kColorChannels = 3;

struct DetectorPicture {
  // The frame itself, or a smaller copy of it.
  cv::Mat rgb;
  // Detector pixels per face-frame pixel, the same in both directions.
  double scale = 1.0;
};

DetectorPicture shrink(const cv::Mat& frame) {
  const double scale =
      static_cast<double>(kDetectionLongEdgePx) / std::max(frame.cols, frame.rows);
  if (scale >= 1.0) return {.rgb = frame};
  const auto edge = [scale](int pixels) {
    return std::max(1, static_cast<int>(std::nearbyint(pixels * scale)));
  };
  DetectorPicture picture{.scale = scale};
  cv::resize(frame, picture.rgb, cv::Size(edge(frame.cols), edge(frame.rows)), 0, 0,
             cv::INTER_AREA);
  return picture;
}

int padded(int edge) {
  return (edge + kYunetInputMultiple - 1) / kYunetInputMultiple * kYunetInputMultiple;
}

// Planar blue, green, red from 0 to 255, with black to the right of and
// below the picture.
std::vector<float> planar_bgr(const cv::Mat& rgb, const FrameSize& input) {
  const std::size_t plane = static_cast<std::size_t>(input.width) * input.height;
  std::vector<float> values(plane * kColorChannels, 0.0F);
  for (int y = 0; y < rgb.rows; ++y) {
    const auto* pixel = rgb.ptr<std::uint8_t>(y);
    const std::size_t row = static_cast<std::size_t>(y) * input.width;
    for (int x = 0; x < rgb.cols; ++x, pixel += kColorChannels) {
      for (int channel = 0; channel < kColorChannels; ++channel) {
        values[plane * channel + row + x] = pixel[kColorChannels - 1 - channel];
      }
    }
  }
  return values;
}

std::span<const float> output_named(const std::vector<svp::models::OnnxTensor>& outputs,
                                    const std::string& name) {
  const auto found = std::find_if(outputs.begin(), outputs.end(),
                                  [&](const auto& output) { return output.name == name; });
  if (found == outputs.end()) {
    throw FaceCaptureError("the face detector has no output " + name);
  }
  return found->data;
}

std::vector<FoundFace> run_detector(const FaceModel& detector, const cv::Mat& rgb) {
  const FrameSize input{padded(rgb.cols), padded(rgb.rows)};
  const std::vector<float> values = planar_bgr(rgb, input);
  const auto outputs = detector.session->run_all_outputs(
      kInputName, values.data(), values.size(), {1, kColorChannels, input.height, input.width});
  std::vector<YunetGrid> grids;
  for (const int stride : kYunetStrides) {
    const std::string suffix = "_" + std::to_string(stride);
    grids.push_back({.stride = stride,
                     .class_scores = output_named(outputs, "cls" + suffix),
                     .object_scores = output_named(outputs, "obj" + suffix),
                     .boxes = output_named(outputs, "bbox" + suffix),
                     .points = output_named(outputs, "kps" + suffix)});
  }
  return decode_yunet(grids, input, kMinConfidence);
}

void map_to_frame(FoundFace& face, double scale) {
  for (double* edge : {&face.box.x0, &face.box.y0, &face.box.x1, &face.box.y1}) *edge /= scale;
  for (FacePoint& point : face.landmarks) {
    point.x /= scale;
    point.y /= scale;
  }
}

}  // namespace

std::vector<FoundFace> find_faces(const FaceModel& detector, const FaceFrameView& frame) {
  const DetectorPicture picture = shrink(frame_pixels(frame));
  std::vector<FoundFace> faces;
  try {
    faces = run_detector(detector, picture.rgb);
  } catch (const FaceCaptureError&) {
    throw;
  } catch (const std::exception& error) {
    throw FaceCaptureError("the face detector failed: " + std::string(error.what()));
  }
  for (FoundFace& face : faces) map_to_frame(face, picture.scale);
  return faces;
}

}  // namespace svp::vision::face_capture
