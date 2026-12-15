#include "svp/vision/face_capture/face_geometry.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace svp::vision::face_capture {
namespace {

constexpr double kSixDecimals = 1'000'000.0;
constexpr double kTwoDecimals = 100.0;

// Adding zero turns a rounded -0.0 into 0.0, so both write as 0.
double round_to(double value, double scale) { return std::round(value * scale) / scale + 0.0; }

void require_positive(const FrameSize& size) {
  if (size.width <= 0 || size.height <= 0) {
    throw std::invalid_argument("face capture needs a positive frame size");
  }
}

}  // namespace

FrameSize source_display_size(const svp::media::DisplayGeometry& display) {
  if (display.oriented_width <= 0 || display.oriented_height <= 0 ||
      display.display_width_units <= 0 || display.display_height_units <= 0) {
    throw std::invalid_argument("face capture needs a positive display geometry");
  }
  const double aspect = static_cast<double>(display.display_width_units) /
                        static_cast<double>(display.display_height_units);
  const int width = static_cast<int>(std::lround(display.oriented_height * aspect));
  if (width >= display.oriented_width) return {width, display.oriented_height};
  return {display.oriented_width,
          static_cast<int>(std::lround(display.oriented_width / aspect))};
}

FrameSize face_frame_size(const FrameSize& source_display) {
  require_positive(source_display);
  const int long_edge = std::max(source_display.width, source_display.height);
  if (long_edge <= kFaceFrameLongEdgePx) return source_display;
  const double scale = static_cast<double>(kFaceFrameLongEdgePx) / long_edge;
  const auto reduced = [scale](int edge) {
    return std::max(1, static_cast<int>(std::lround(edge * scale)));
  };
  return {reduced(source_display.width), reduced(source_display.height)};
}

std::optional<FaceBox> cut_to_frame(const FaceBox& box, const FrameSize& frame) {
  const FaceBox cut{.x0 = std::max(box.x0, 0.0),
                    .y0 = std::max(box.y0, 0.0),
                    .x1 = std::min(box.x1, static_cast<double>(frame.width)),
                    .y1 = std::min(box.y1, static_cast<double>(frame.height))};
  // Also false for a box that is not a number.
  if (!(cut.width() > 0.0) || !(cut.height() > 0.0)) return std::nullopt;
  return cut;
}

double box_iou(const FaceBox& left, const FaceBox& right) {
  const double width = std::min(left.x1, right.x1) - std::max(left.x0, right.x0);
  const double height = std::min(left.y1, right.y1) - std::max(left.y0, right.y0);
  if (width <= 0.0 || height <= 0.0) return 0.0;
  const double shared = width * height;
  return shared / (left.width() * left.height() + right.width() * right.height() - shared);
}

double source_display_height(const FaceBox& box, const FrameSize& face_frame,
                             const FrameSize& source_display) {
  return box.height() * source_display.height / face_frame.height;
}

std::array<double, 4> recorded_box_norm(const FaceBox& box, const FrameSize& frame) {
  return {round_to(box.x0 / frame.width, kSixDecimals),
          round_to(box.y0 / frame.height, kSixDecimals),
          round_to(box.x1 / frame.width, kSixDecimals),
          round_to(box.y1 / frame.height, kSixDecimals)};
}

std::array<std::int64_t, 4> recorded_box_px(const FaceBox& box, const FrameSize& frame,
                                            const FrameSize& raster) {
  const auto low = [](double edge, int from, int to) {
    return std::clamp<std::int64_t>(static_cast<std::int64_t>(std::floor(edge * to / from)), 0,
                                    to - 1);
  };
  const auto high = [](double edge, int from, int to) {
    return std::clamp<std::int64_t>(static_cast<std::int64_t>(std::ceil(edge * to / from)), 1, to);
  };
  return {low(box.x0, frame.width, raster.width), low(box.y0, frame.height, raster.height),
          high(box.x1, frame.width, raster.width), high(box.y1, frame.height, raster.height)};
}

SnapshotSquare snapshot_square(const FaceBox& box) {
  const double longer = std::max(box.width(), box.height());
  const auto side = static_cast<std::int64_t>(std::ceil(longer * (1.0 + 2.0 * kSnapshotMargin)));
  const double half = static_cast<double>(side) / 2.0;
  return {.x0 = static_cast<std::int64_t>(std::floor((box.x0 + box.x1) / 2.0 - half)),
          .y0 = static_cast<std::int64_t>(std::floor((box.y0 + box.y1) / 2.0 - half)),
          .side = side};
}

std::array<double, 4> recorded_crop_box_norm(const SnapshotSquare& square,
                                             const FrameSize& frame) {
  return {round_to(static_cast<double>(square.x0) / frame.width, kSixDecimals),
          round_to(static_cast<double>(square.y0) / frame.height, kSixDecimals),
          round_to(static_cast<double>(square.x0 + square.side) / frame.width, kSixDecimals),
          round_to(static_cast<double>(square.y0 + square.side) / frame.height, kSixDecimals)};
}

FaceLandmarks recorded_landmarks_px(const FaceLandmarks& landmarks,
                                    const SnapshotSquare& square) {
  const double scale = static_cast<double>(kSnapshotEdgePx) / static_cast<double>(square.side);
  FaceLandmarks recorded;
  for (std::size_t index = 0; index < landmarks.size(); ++index) {
    recorded[index] = {
        round_to((landmarks[index].x - static_cast<double>(square.x0)) * scale, kTwoDecimals),
        round_to((landmarks[index].y - static_cast<double>(square.y0)) * scale, kTwoDecimals)};
  }
  return recorded;
}

double recorded_confidence(double confidence) { return round_to(confidence, kSixDecimals); }

}  // namespace svp::vision::face_capture
