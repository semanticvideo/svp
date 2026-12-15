#include "yunet_decoder.hpp"

#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace svp::vision::face_capture {
namespace {

constexpr std::size_t kBoxValues = 4;
constexpr std::size_t kPointValues = 2 * kFaceLandmarkCount;

void require_shape(const YunetGrid& grid, std::size_t cells) {
  if (grid.class_scores.size() != cells || grid.object_scores.size() != cells ||
      grid.boxes.size() != cells * kBoxValues || grid.points.size() != cells * kPointValues) {
    throw FaceCaptureError("the face detector's stride " + std::to_string(grid.stride) +
                           " output does not fit its input");
  }
}

// The geometric mean of the two scores, as YuNet is trained to be read.
double confidence_of(float class_score, float object_score) {
  const double object = std::clamp(static_cast<double>(object_score), 0.0, 1.0);
  const double face = std::clamp(static_cast<double>(class_score), 0.0, 1.0);
  return recorded_confidence(std::sqrt(face * object));
}

FoundFace face_at(const YunetGrid& grid, std::size_t cell, double column, double row,
                  double confidence) {
  const double stride = grid.stride;
  const auto box = grid.boxes.subspan(cell * kBoxValues, kBoxValues);
  const auto points = grid.points.subspan(cell * kPointValues, kPointValues);
  const double center_x = (column + box[0]) * stride;
  const double center_y = (row + box[1]) * stride;
  const double half_width = std::exp(static_cast<double>(box[2])) * stride / 2.0;
  const double half_height = std::exp(static_cast<double>(box[3])) * stride / 2.0;
  FoundFace face{.box = {.x0 = center_x - half_width,
                         .y0 = center_y - half_height,
                         .x1 = center_x + half_width,
                         .y1 = center_y + half_height},
                 .confidence = confidence};
  for (std::size_t point = 0; point < kFaceLandmarkCount; ++point) {
    face.landmarks[point] = {(points[2 * point] + column) * stride,
                             (points[2 * point + 1] + row) * stride};
  }
  return face;
}

}  // namespace

std::vector<FoundFace> decode_yunet(std::span<const YunetGrid> grids, const FrameSize& input,
                                    double min_confidence) {
  std::vector<FoundFace> faces;
  for (const YunetGrid& grid : grids) {
    const auto columns = static_cast<std::size_t>(input.width / grid.stride);
    const auto rows = static_cast<std::size_t>(input.height / grid.stride);
    require_shape(grid, columns * rows);
    for (std::size_t cell = 0; cell < columns * rows; ++cell) {
      const double confidence = confidence_of(grid.class_scores[cell], grid.object_scores[cell]);
      // Also skips a score that is not a number.
      if (!(confidence >= min_confidence)) continue;
      faces.push_back(face_at(grid, cell, static_cast<double>(cell % columns),
                              static_cast<double>(cell / columns), confidence));
    }
  }
  return faces;
}

}  // namespace svp::vision::face_capture
