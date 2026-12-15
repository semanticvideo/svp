#include "face_matcher.hpp"

#include "frame_pixels.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>
#include <string>

namespace svp::vision::face_capture {
namespace {

constexpr char kInputName[] = "data";
constexpr int kColorChannels = 3;
constexpr int kMatcherEdgePx = 112;
// Where SFace was trained to see the five points, in its input's pixels and
// in the detector's order.
const std::array<cv::Point2f, kFaceLandmarkCount> kMatcherPoints{
    cv::Point2f{38.2946F, 51.6963F}, cv::Point2f{73.5318F, 51.5014F},
    cv::Point2f{56.0252F, 71.7366F}, cv::Point2f{41.5493F, 92.3655F},
    cv::Point2f{70.7299F, 92.2041F}};

// Planar red, green, blue from 0 to 255.
std::vector<float> planar_rgb(const cv::Mat& rgb) {
  const std::size_t plane = static_cast<std::size_t>(rgb.cols) * rgb.rows;
  std::vector<float> values(plane * kColorChannels);
  for (int y = 0; y < rgb.rows; ++y) {
    const auto* pixel = rgb.ptr<std::uint8_t>(y);
    const std::size_t row = static_cast<std::size_t>(y) * rgb.cols;
    for (int x = 0; x < rgb.cols; ++x, pixel += kColorChannels) {
      for (int channel = 0; channel < kColorChannels; ++channel) {
        values[plane * channel + row + x] = pixel[channel];
      }
    }
  }
  return values;
}

void scale_to_unit_length(std::vector<float>& vector) {
  double squares = 0.0;
  for (const float value : vector) squares += static_cast<double>(value) * value;
  const double length = std::sqrt(squares);
  if (vector.size() != kMatcherVectorLength || !std::isfinite(length) || length == 0.0) {
    throw FaceCaptureError("the face matcher returned no usable vector");
  }
  for (float& value : vector) value = static_cast<float>(value / length);
}

}  // namespace

std::optional<cv::Mat> line_up_face(const FaceFrameView& frame, const FaceLandmarks& landmarks) {
  std::vector<cv::Point2f> points;
  for (const FacePoint& point : landmarks) {
    points.emplace_back(static_cast<float>(point.x), static_cast<float>(point.y));
  }
  const std::vector<cv::Point2f> expected(kMatcherPoints.begin(), kMatcherPoints.end());
  // A turn, one scale and a shift. LMEDS lets one badly placed point stray.
  const cv::Mat placement =
      cv::estimateAffinePartial2D(points, expected, cv::noArray(), cv::LMEDS);
  if (placement.empty() || !cv::checkRange(placement)) return std::nullopt;
  cv::Mat lined_up;
  cv::warpAffine(frame_pixels(frame), lined_up, placement,
                 cv::Size(kMatcherEdgePx, kMatcherEdgePx), cv::INTER_LINEAR);
  return lined_up;
}

std::vector<float> describe_face(const FaceModel& matcher, const cv::Mat& lined_up) {
  const std::vector<float> values = planar_rgb(lined_up);
  std::vector<float> vector;
  try {
    vector = matcher.session->run_raw(kInputName, values.data(), values.size(),
                                      {1, kColorChannels, lined_up.rows, lined_up.cols});
  } catch (const std::exception& error) {
    throw FaceCaptureError("the face matcher failed: " + std::string(error.what()));
  }
  scale_to_unit_length(vector);
  return vector;
}

}  // namespace svp::vision::face_capture
