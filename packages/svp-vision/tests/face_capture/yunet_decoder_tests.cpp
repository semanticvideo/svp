// YuNet's answer turned into boxes, on made-up tensors.

#include "face_capture/yunet_decoder.hpp"
#include "face_test_support.hpp"

#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <cmath>
#include <limits>
#include <vector>

namespace {

using namespace svp::vision::face_capture;
using face_test::rejects;
using face_test::require;

// One grid's tensors, all zero until a cell is filled.
struct Tensors {
  int stride;
  std::size_t columns;
  std::vector<float> class_scores, object_scores, boxes, points;

  Tensors(int stride_px, const FrameSize& input)
      : stride(stride_px), columns(static_cast<std::size_t>(input.width / stride_px)) {
    const std::size_t cells = columns * static_cast<std::size_t>(input.height / stride_px);
    class_scores.resize(cells);
    object_scores.resize(cells);
    boxes.resize(cells * 4);
    points.resize(cells * 10);
  }

  void score(std::size_t column, std::size_t row, float class_score, float object_score) {
    class_scores.at(row * columns + column) = class_score;
    object_scores.at(row * columns + column) = object_score;
  }

  [[nodiscard]] YunetGrid grid() const {
    return {stride, class_scores, object_scores, boxes, points};
  }
};

bool near(double left, double right) { return std::abs(left - right) < 1e-4; }

void a_cell_becomes_a_box() {
  const FrameSize input{64, 32};
  Tensors tensors(16, input);
  tensors.score(3, 1, 0.81F, 1.0F);
  const std::size_t cell = 1 * tensors.columns + 3;
  // A quarter cell right and half a cell down; two cells wide, one tall.
  tensors.boxes[cell * 4 + 0] = 0.25F;
  tensors.boxes[cell * 4 + 1] = 0.5F;
  tensors.boxes[cell * 4 + 2] = std::log(2.0F);
  tensors.boxes[cell * 4 + 3] = 0.0F;
  for (std::size_t point = 0; point < kFaceLandmarkCount; ++point) {
    tensors.points[cell * 10 + 2 * point] = 0.125F * static_cast<float>(point);
    tensors.points[cell * 10 + 2 * point + 1] = -0.5F;
  }
  const std::vector grids{tensors.grid()};
  const auto faces = decode_yunet(grids, input, 0.8);
  require(faces.size() == 1, "one cell is above the limit");
  const FoundFace& face = faces.front();
  require(near(face.confidence, 0.9), "confidence is the geometric mean of the scores");
  require(near(face.box.x0, 36) && near(face.box.x1, 68) && near(face.box.y0, 16) &&
              near(face.box.y1, 32),
          "the box is placed from its cell");
  require(near(face.landmarks[0].x, 48) && near(face.landmarks[4].x, 56) &&
              near(face.landmarks[0].y, 8),
          "the points are placed from their cell");
}

void faces_come_in_grid_order() {
  const FrameSize input{64, 64};
  Tensors fine(8, input);
  Tensors coarse(32, input);
  fine.score(5, 4, 1.0F, 0.9F);
  fine.score(6, 2, 1.0F, 0.85F);
  coarse.score(0, 0, 1.0F, 1.0F);
  const std::vector grids{fine.grid(), coarse.grid()};
  const auto faces = decode_yunet(grids, input, 0.8);
  require(faces.size() == 3 && faces[0].box.y0 < faces[1].box.y0 &&
              faces[2].confidence == 1.0,
          "grid by grid, then row by row");
}

void scores_are_read_safely() {
  const FrameSize input{32, 32};
  Tensors tensors(8, input);
  tensors.score(0, 0, 4.0F, 4.0F);
  tensors.score(1, 0, std::numeric_limits<float>::quiet_NaN(), 1.0F);
  tensors.score(2, 0, -1.0F, -1.0F);
  tensors.score(3, 0, 0.8F, 0.79F);
  const std::vector grids{tensors.grid()};
  const auto faces = decode_yunet(grids, input, 0.8);
  require(faces.size() == 1 && faces.front().confidence == 1.0,
          "scores are cut to 0..1, and a score that is no number is no face");
}

void wrong_shapes_are_refused() {
  const FrameSize input{64, 64};
  const Tensors tensors(8, {32, 64});
  const std::vector grids{tensors.grid()};
  require(rejects<FaceCaptureError>([&] { (void)decode_yunet(grids, input, 0.8); }),
          "a grid of another picture size");
}

}  // namespace

int main() {
  return face_test::run([] {
    a_cell_becomes_a_box();
    faces_come_in_grid_order();
    scores_are_read_safely();
    wrong_shapes_are_refused();
  });
}
