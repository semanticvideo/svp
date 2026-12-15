#pragma once

// A frame with cartoon faces that the face detector takes for real ones.

#include "svp/vision/face_capture/face_frame_analysis.hpp"

#include <algorithm>
#include <cstdint>
#include <opencv2/imgproc.hpp>
#include <vector>

namespace face_test {

struct DrawnFace {
  int center_x;
  int center_y;
  // About half the face's height.
  int size;
  cv::Scalar skin_rgb{225, 180, 150};
  cv::Scalar hair_rgb{70, 50, 40};
};

struct DrawnFrame {
  svp::vision::face_capture::FrameSize size;
  std::vector<std::uint8_t> rgb;

  [[nodiscard]] svp::vision::face_capture::FaceFrameView view() const { return {size, rgb}; }
};

inline void draw(cv::Mat& image, const DrawnFace& face) {
  const auto oval = [&](double x, double y, double half_width, double half_height,
                        const cv::Scalar& color) {
    const auto pixels = [&](double value) { return static_cast<int>(value * face.size); };
    cv::ellipse(image, {face.center_x + pixels(x), face.center_y + pixels(y)},
                {std::max(1, pixels(half_width)), std::max(1, pixels(half_height))}, 0, 0, 360,
                color, cv::FILLED);
  };
  oval(0, -0.12, 0.80, 1.0, face.hair_rgb);
  oval(0, 0, 0.68, 0.92, face.skin_rgb);
  for (const int side : {-1, 1}) {
    oval(side * 0.28, -0.15, 0.14, 0.07, {245, 245, 245});
    oval(side * 0.28, -0.15, 0.065, 0.065, {40, 40, 40});
    oval(side * 0.28, -0.30, 0.17, 0.04, face.hair_rgb);
  }
  oval(0, 0.10, 0.07, 0.16, face.skin_rgb * 0.88);
  oval(0, 0.22, 0.11, 0.05, face.skin_rgb * 0.7);
  oval(0, 0.48, 0.24, 0.08, {170, 70, 70});
}

inline DrawnFrame draw_frame(const svp::vision::face_capture::FrameSize& size,
                             const std::vector<DrawnFace>& faces) {
  DrawnFrame frame{size, std::vector<std::uint8_t>(
                             static_cast<std::size_t>(size.width) * size.height * 3, 110)};
  cv::Mat image(size.height, size.width, CV_8UC3, frame.rgb.data());
  for (const DrawnFace& face : faces) draw(image, face);
  return frame;
}

}  // namespace face_test
