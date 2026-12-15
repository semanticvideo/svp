// Which detections of a frame the policy keeps.

#include "face_capture/face_selection.hpp"
#include "face_test_support.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <limits>
#include <vector>

namespace {

using namespace svp::vision::face_capture;
using face_test::require;

constexpr FrameSize kFrame{1920, 1080};
constexpr double kEdge = kMinFaceHeightPx * 2;

FoundFace face(double x, double y, double confidence, double width = kEdge,
               double height = kEdge) {
  return {.box = {x, y, x + width, y + height}, .landmarks = {}, .confidence = confidence};
}

void the_order_is_confidence_then_position() {
  const std::vector found{face(0, 0, 0.85), face(200, 0, 0.9), face(400, 0, 0.95),
                          face(600, 0, 0.9)};
  const auto selected = select_faces(found, kFrame, kFrame);
  require(selected.faces == std::vector{found[2], found[1], found[3], found[0]},
          "highest first, and equal ones as the detector gave them");
}

void boxes_are_cut_before_they_are_judged() {
  const double outside = kEdge - kMinFaceHeightPx;
  const auto kept = select_faces({face(0, -outside, 0.9)}, kFrame, kFrame);
  require(kept.faces.size() == 1 && kept.faces[0].box == FaceBox{0, 0, kEdge, kMinFaceHeightPx},
          "a box is cut to the frame");
  require(select_faces({face(0, -outside - 1, 0.9)}, kFrame, kFrame).faces.empty(),
          "only the part inside the frame counts as height");
  require(select_faces({face(-kEdge - 1, 0, 0.9)}, kFrame, kFrame).faces.empty(),
          "a box beside the frame is no face");
}

void height_is_measured_in_the_source() {
  const std::vector found{face(0, 0, 0.9, kEdge, kMinFaceHeightPx * 0.6)};
  require(select_faces(found, kFrame, kFrame).faces.empty(), "too small at this size");
  require(select_faces(found, kFrame, {kFrame.width * 2, kFrame.height * 2}).faces.size() == 1,
          "large enough in a source of twice the size");
}

void uncertain_faces_are_dropped() {
  FoundFace lost = face(0, 0, 0.95);
  lost.landmarks[2].x = std::numeric_limits<double>::infinity();
  require(select_faces({face(0, 0, kMinConfidence - 0.000001), lost}, kFrame, kFrame)
              .faces.empty(),
          "below the limit, or without points");
  require(select_faces({face(0, 0, kMinConfidence)}, kFrame, kFrame).faces.size() == 1,
          "the limit itself is enough");
}

void duplicates_leave_the_best() {
  // Shifted by a third, two equal boxes overlap by a half; by 2/3, by a fifth.
  const std::vector found{face(0, 0, 0.85), face(kEdge / 3, 0, 0.9), face(kEdge, 0, 0.82)};
  const auto selected = select_faces(found, kFrame, kFrame);
  require(selected.faces == std::vector{found[1], found[2]},
          "the more confident one stays, and a neighbor is not a duplicate");
  const std::vector equal{face(0, 0, 0.9), face(1, 0, 0.9)};
  require(select_faces(equal, kFrame, kFrame).faces == std::vector{equal[0]},
          "of two equal ones the detector's first stays");
}

void a_crowd_is_limited_and_counted() {
  constexpr FrameSize wide{100'000, 1080};
  std::vector<FoundFace> crowd;
  for (std::size_t index = 0; index < kMaxDetectionsPerFrame + 5; ++index) {
    crowd.push_back(face(static_cast<double>(index) * kEdge * 2, 0,
                         kMinConfidence + 0.001 * static_cast<double>(index)));
  }
  // A duplicate is not one face too many.
  crowd.push_back(face(0, 0, kMinConfidence));
  const auto selected = select_faces(crowd, wide, wide);
  require(selected.faces.size() == kMaxDetectionsPerFrame && selected.over_cap == 5,
          "the rest is counted");
  require(selected.faces.back().confidence > crowd[4].confidence, "the least certain are dropped");
}

}  // namespace

int main() {
  return face_test::run([] {
    the_order_is_confidence_then_position();
    boxes_are_cut_before_they_are_judged();
    height_is_measured_in_the_source();
    uncertain_faces_are_dropped();
    duplicates_leave_the_best();
    a_crowd_is_limited_and_counted();
  });
}
