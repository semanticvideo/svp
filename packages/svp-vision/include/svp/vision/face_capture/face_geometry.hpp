#pragma once

// The coordinates of RC2 §13.5: the face frame, a detected box in it, the
// recorded forms of that box, and the snapshot square. The builder writes
// with these functions and the validator checks with them.

#include "svp/media/canonical_raster.hpp"

#include <array>
#include <cstdint>
#include <optional>

namespace svp::vision::face_capture {

struct FrameSize {
  int width = 0;
  int height = 0;

  bool operator==(const FrameSize&) const = default;
};

// The source's displayed frame in pixels: rotated upright, with square
// pixels. The stored pixels are stretched, never dropped.
[[nodiscard]] FrameSize source_display_size(const svp::media::DisplayGeometry& display);

// The frame faces are found in and cut from: the displayed frame, reduced to
// kFaceFrameLongEdgePx when its long edge is longer. Throws
// std::invalid_argument for a non-positive size.
[[nodiscard]] FrameSize face_frame_size(const FrameSize& source_display);

// A box in face-frame pixels, fractional, from its left and top edges to its
// right and bottom edges.
struct FaceBox {
  double x0 = 0.0;
  double y0 = 0.0;
  double x1 = 0.0;
  double y1 = 0.0;

  [[nodiscard]] double width() const noexcept { return x1 - x0; }
  [[nodiscard]] double height() const noexcept { return y1 - y0; }
  bool operator==(const FaceBox&) const = default;
};

struct FacePoint {
  double x = 0.0;
  double y = 0.0;

  bool operator==(const FacePoint&) const = default;
};

inline constexpr std::size_t kFaceLandmarkCount = 5;
// In the detector's order: the eye on the left side of the picture, the eye
// on the right side, the nose tip, the mouth corner on the left side, the
// mouth corner on the right side.
using FaceLandmarks = std::array<FacePoint, kFaceLandmarkCount>;

// The part of `box` inside the frame; nullopt when there is none.
[[nodiscard]] std::optional<FaceBox> cut_to_frame(const FaceBox& box, const FrameSize& frame);

[[nodiscard]] double box_iou(const FaceBox& left, const FaceBox& right);

// The height of `box` in source display pixels.
[[nodiscard]] double source_display_height(const FaceBox& box, const FrameSize& face_frame,
                                           const FrameSize& source_display);

// box_norm: [x0, y0, x1, y1] as fractions of the frame, to six decimals.
[[nodiscard]] std::array<double, 4> recorded_box_norm(const FaceBox& box, const FrameSize& frame);

// box_px: the smallest whole-pixel box on the `raster` that covers `box`.
[[nodiscard]] std::array<std::int64_t, 4> recorded_box_px(const FaceBox& box,
                                                          const FrameSize& frame,
                                                          const FrameSize& raster);

// The square of whole face-frame pixels a snapshot shows. It may extend
// outside the frame.
struct SnapshotSquare {
  std::int64_t x0 = 0;
  std::int64_t y0 = 0;
  std::int64_t side = 0;

  bool operator==(const SnapshotSquare&) const = default;
};

[[nodiscard]] SnapshotSquare snapshot_square(const FaceBox& box);

// crop_box_norm: the square as fractions of the frame, to six decimals.
[[nodiscard]] std::array<double, 4> recorded_crop_box_norm(const SnapshotSquare& square,
                                                           const FrameSize& frame);

// landmarks_px: face-frame points in snapshot pixels, to two decimals.
[[nodiscard]] FaceLandmarks recorded_landmarks_px(const FaceLandmarks& landmarks,
                                                  const SnapshotSquare& square);

// The recorded form of a detection confidence, to six decimals.
[[nodiscard]] double recorded_confidence(double confidence);

}  // namespace svp::vision::face_capture
