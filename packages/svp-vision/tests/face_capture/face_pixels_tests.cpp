// Snapshot squares and lined-up faces cut out of made-up pixels.

#include "face_capture/face_matcher.hpp"
#include "face_capture/snapshot_cut.hpp"
#include "face_test_support.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

using namespace svp::vision::face_capture;
using face_test::require;

struct Picture {
  FrameSize size;
  std::vector<std::uint8_t> rgb;

  Picture(int width, int height)
      : size{width, height}, rgb(static_cast<std::size_t>(width) * height * 3) {}
  std::uint8_t* at(int x, int y) { return &rgb[(static_cast<std::size_t>(y) * size.width + x) * 3]; }
  [[nodiscard]] FaceFrameView view() const { return {size, rgb}; }
};

// Every pixel differs from its neighbors and tells where it came from.
Picture ramp(int width, int height) {
  Picture picture(width, height);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      picture.at(x, y)[0] = static_cast<std::uint8_t>(1 + x % 255);
      picture.at(x, y)[1] = static_cast<std::uint8_t>(1 + y % 255);
      picture.at(x, y)[2] = 200;
    }
  }
  return picture;
}

const std::uint8_t* snapshot_at(const std::vector<std::uint8_t>& snapshot, int x, int y) {
  return &snapshot[(static_cast<std::size_t>(y) * kSnapshotEdgePx + x) * 3];
}

void a_square_of_the_picture_size_is_copied() {
  Picture picture = ramp(600, 500);
  const auto snapshot = cut_snapshot(picture.view(), {.x0 = 70, .y0 = 40, .side = kSnapshotEdgePx});
  for (const int edge : {0, 100, kSnapshotEdgePx - 1}) {
    const auto* pixel = snapshot_at(snapshot, edge, edge);
    const auto* source = picture.at(70 + edge, 40 + edge);
    require(pixel[0] == source[0] && pixel[1] == source[1] && pixel[2] == source[2],
            "red, green and blue stay in place");
  }
}

void outside_the_frame_is_black() {
  for (const int scale : {1, 2}) {
    Picture picture(300, 300);
    std::fill(picture.rgb.begin(), picture.rgb.end(), std::uint8_t{90});
    const int side = kSnapshotEdgePx * scale;
    const auto snapshot = cut_snapshot(picture.view(), {.x0 = -side / 2, .y0 = 0, .side = side});
    require(snapshot_at(snapshot, kSnapshotEdgePx / 2 - 2, 10)[0] == 0, "black beside the frame");
    require(snapshot_at(snapshot, kSnapshotEdgePx / 2 + 2, 10)[0] == 90, "the frame's own pixels");
  }
}

void large_squares_are_averaged_and_small_ones_enlarged() {
  Picture stripes(1024, 1024);
  for (int y = 0; y < 1024; ++y) {
    for (int x = 0; x < 1024; x += 2) stripes.at(x, y)[0] = 200;
  }
  const auto small = cut_snapshot(stripes.view(), {.side = 4 * kSnapshotEdgePx});
  require(snapshot_at(small, 17, 33)[0] == 100, "all pixels count when shrinking");

  Picture halves(64, 64);
  for (int y = 0; y < 64; ++y) {
    for (int x = 32; x < 64; ++x) halves.at(x, y)[0] = 200;
  }
  const auto large = cut_snapshot(halves.view(), {.side = 64});
  const int middle = snapshot_at(large, kSnapshotEdgePx / 2, 9)[0];
  require(middle > 0 && middle < 200, "an edge is smooth when enlarging");
}

void a_turned_face_stands_upright() {
  // Dots at the five points of a face that is enlarged, turned and shifted.
  // Lined up, the same five places show them at any angle.
  for (const double angle : {0.0, 0.6}) {
    Picture picture(900, 900);
    const FaceLandmarks upright{{{-70, -60}, {70, -60}, {0, 20}, {-58, 104}, {58, 104}}};
    FaceLandmarks points;
    for (std::size_t index = 0; index < points.size(); ++index) {
      const auto& point = upright[index];
      points[index] = {450 + point.x * std::cos(angle) - point.y * std::sin(angle),
                       450 + point.x * std::sin(angle) + point.y * std::cos(angle)};
      for (int y = -9; y <= 9; ++y) {
        for (int x = -9; x <= 9; ++x) {
          picture.at(static_cast<int>(points[index].x) + x,
                     static_cast<int>(points[index].y) + y)[1] = 255;
        }
      }
    }
    const auto lined_up = line_up_face(picture.view(), points);
    require(lined_up && lined_up->rows == 112 && lined_up->cols == 112, "the matcher's size");
    // The eyes' row, left to right: dark, eye, dark, eye, dark.
    const auto green = [&](int x, int y) { return lined_up->ptr<std::uint8_t>(y)[3 * x + 1]; };
    require(green(38, 52) > 200 && green(74, 52) > 200 && green(56, 72) > 200 &&
                green(42, 92) > 200 && green(70, 92) > 200,
            "eyes, nose and mouth lie where the matcher expects them");
    require(green(56, 52) == 0 && green(5, 52) == 0, "and nowhere else");
  }
}

void points_in_one_place_are_no_face() {
  const Picture picture(200, 200);
  FaceLandmarks points;
  points.fill({50, 50});
  require(!line_up_face(picture.view(), points), "no placement fits");
}

}  // namespace

int main() {
  return face_test::run([] {
    a_square_of_the_picture_size_is_copied();
    outside_the_frame_is_black();
    large_squares_are_averaged_and_small_ones_enlarged();
    a_turned_face_stands_upright();
    points_in_one_place_are_no_face();
  });
}
