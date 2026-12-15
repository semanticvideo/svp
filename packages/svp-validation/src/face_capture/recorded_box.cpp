#include "face_capture/recorded_box.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;
using policy::FaceBox;
using policy::FrameSize;
using policy::SnapshotSquare;

// The tolerance in face-frame pixels.
struct EdgeTolerance {
  double x = 0.0;
  double y = 0.0;
};

EdgeTolerance edge_tolerance(const FrameSize& frame) {
  return {.x = kNormalizedTolerance * frame.width, .y = kNormalizedTolerance * frame.height};
}

FaceBox frame_box(const NormalizedBox& box, const FrameSize& frame) {
  return {.x0 = box[0] * frame.width,
          .y0 = box[1] * frame.height,
          .x1 = box[2] * frame.width,
          .y1 = box[3] * frame.height};
}

// The box with its left and top edges moved by `low` tolerances and its
// right and bottom edges by `high`.
FaceBox moved(const FaceBox& box, const EdgeTolerance& tolerance, double low, double high) {
  return {.x0 = box.x0 + low * tolerance.x,
          .y0 = box.y0 + low * tolerance.y,
          .x1 = box.x1 + high * tolerance.x,
          .y1 = box.y1 + high * tolerance.y};
}

// How far the overlap of the two measured boxes may be from that of the
// recorded ones. Moving the edges of a box by (dx, dy) changes its area, and
// so the intersection and the union, by at most 2 dx h + 2 dy w; relative to
// the union, which is no smaller than the box, that is 2 dx / w + 2 dy / h
// for each of the two.
double iou_tolerance(const FaceBox& left, const FaceBox& right, const EdgeTolerance& tolerance) {
  const auto share = [&](const FaceBox& box) {
    return 2.0 * (2.0 * tolerance.x / box.width() + 2.0 * tolerance.y / box.height());
  };
  return share(left) + share(right);
}

bool between(std::int64_t value, std::int64_t low, std::int64_t high) {
  return value >= low && value <= high;
}

// The whole number of face-frame pixels a recorded fraction stands for, when
// it lies in [low, high]. The range also keeps the conversion in bounds.
std::optional<std::int64_t> whole_pixels(double fraction, int frame_edge, std::int64_t low,
                                         std::int64_t high) {
  const double pixels = fraction * frame_edge;
  if (!(pixels > static_cast<double>(low) - 1.0) || !(pixels < static_cast<double>(high) + 1.0)) {
    return std::nullopt;
  }
  const std::int64_t whole = std::llround(pixels);
  if (!between(whole, low, high)) return std::nullopt;
  return whole;
}

}  // namespace

bool has_area(const NormalizedBox& box) { return box[2] > box[0] && box[3] > box[1]; }

bool has_area(const PixelBox& box) { return box[2] > box[0] && box[3] > box[1]; }

bool matches_raster_box(const PixelBox& pixels, const NormalizedBox& box,
                        const FrameSize& face_frame, const FrameSize& raster) {
  const FaceBox recorded = frame_box(box, face_frame);
  const EdgeTolerance tolerance = edge_tolerance(face_frame);
  const PixelBox low =
      policy::recorded_box_px(moved(recorded, tolerance, -1.0, -1.0), face_frame, raster);
  const PixelBox high =
      policy::recorded_box_px(moved(recorded, tolerance, 1.0, 1.0), face_frame, raster);
  for (std::size_t edge = 0; edge < pixels.size(); ++edge) {
    if (!between(pixels[edge], low[edge], high[edge])) return false;
  }
  return true;
}

bool tall_enough(const NormalizedBox& box, const FrameSize& face_frame,
                 const FrameSize& source_display) {
  const FaceBox tallest =
      moved(frame_box(box, face_frame), edge_tolerance(face_frame), -1.0, 1.0);
  return policy::source_display_height(tallest, face_frame, source_display) >=
         policy::kMinFaceHeightPx;
}

bool is_duplicate(const NormalizedBox& left, const NormalizedBox& right,
                  const FrameSize& face_frame) {
  const FaceBox first = frame_box(left, face_frame);
  const FaceBox second = frame_box(right, face_frame);
  return policy::box_iou(first, second) -
             iou_tolerance(first, second, edge_tolerance(face_frame)) >
         policy::kDuplicateIou;
}

bool may_link(const NormalizedBox& earlier, const NormalizedBox& later,
              const FrameSize& face_frame) {
  const FaceBox first = frame_box(earlier, face_frame);
  const FaceBox second = frame_box(later, face_frame);
  const EdgeTolerance tolerance = edge_tolerance(face_frame);
  const double lower = std::min(first.height(), second.height());
  const double higher = std::max(first.height(), second.height());
  const double height_tolerance = 2.0 * tolerance.y;
  return policy::box_iou(first, second) + iou_tolerance(first, second, tolerance) >=
             policy::kMinLinkIou &&
         higher - height_tolerance <= (lower + height_tolerance) * policy::kMaxLinkScale;
}

bool matches_snapshot_square(const NormalizedBox& crop, const NormalizedBox& box,
                             const FrameSize& face_frame) {
  // A square follows from the size of the box and from its center. Moving
  // one edge by two tolerances changes both by at least as much as rounding
  // can, so these four boxes give every square the measured box could have.
  const FaceBox recorded = frame_box(box, face_frame);
  const EdgeTolerance tolerance = edge_tolerance(face_frame);
  const std::array<SnapshotSquare, 4> squares{
      policy::snapshot_square(moved(recorded, tolerance, -2.0, 0.0)),
      policy::snapshot_square(moved(recorded, tolerance, 2.0, 0.0)),
      policy::snapshot_square(moved(recorded, tolerance, 0.0, -2.0)),
      policy::snapshot_square(moved(recorded, tolerance, 0.0, 2.0))};
  SnapshotSquare low = squares.front();
  SnapshotSquare high = squares.front();
  for (const SnapshotSquare& square : squares) {
    low = {std::min(low.x0, square.x0), std::min(low.y0, square.y0),
           std::min(low.side, square.side)};
    high = {std::max(high.x0, square.x0), std::max(high.y0, square.y0),
            std::max(high.side, square.side)};
  }

  const auto x0 = whole_pixels(crop[0], face_frame.width, low.x0, high.x0);
  const auto y0 = whole_pixels(crop[1], face_frame.height, low.y0, high.y0);
  const auto x1 =
      whole_pixels(crop[2], face_frame.width, low.x0 + low.side, high.x0 + high.side);
  if (!x0 || !y0 || !x1 || !between(*x1 - *x0, low.side, high.side)) return false;
  // The other edges follow, and each must be written as the square gives it.
  const NormalizedBox expected = policy::recorded_crop_box_norm(
      {.x0 = *x0, .y0 = *y0, .side = *x1 - *x0}, face_frame);
  for (std::size_t edge = 0; edge < crop.size(); ++edge) {
    if (!(std::abs(crop[edge] - expected[edge]) <= kNormalizedTolerance)) return false;
  }
  return true;
}

}  // namespace svp::validation::face_capture
