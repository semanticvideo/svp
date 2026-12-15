#pragma once

// Turns YuNet's raw outputs into boxes. The model answers on three grids: one
// anchor per 8, 16 and 32 input pixels, each with a class score, an object
// score, a box and five points relative to its grid cell.

#include "svp/vision/face_capture/face_geometry.hpp"

#include <array>
#include <span>
#include <vector>

namespace svp::vision::face_capture {

inline constexpr std::array kYunetStrides{8, 16, 32};
// The input's sides must be multiples of the largest stride.
inline constexpr int kYunetInputMultiple = 32;

// One grid's outputs, cells in row order. Views into the model's answer.
struct YunetGrid {
  int stride = 0;
  std::span<const float> class_scores;
  std::span<const float> object_scores;
  std::span<const float> boxes;
  std::span<const float> points;
};

struct FoundFace {
  FaceBox box;
  FaceLandmarks landmarks;
  // recorded_confidence() of the score, so that everything that ranks faces
  // ranks them by the number a package states.
  double confidence = 0.0;

  bool operator==(const FoundFace&) const = default;
};

// Every anchor with at least `min_confidence`, in input pixels, in the
// detector's order: grid by grid as given, then row by row. Throws
// FaceCaptureError when a grid does not have one value set per cell of an
// `input`-sized picture.
[[nodiscard]] std::vector<FoundFace> decode_yunet(std::span<const YunetGrid> grids,
                                                  const FrameSize& input, double min_confidence);

}  // namespace svp::vision::face_capture
