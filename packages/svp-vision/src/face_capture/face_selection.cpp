#include "face_selection.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>
#include <cmath>

namespace svp::vision::face_capture {
namespace {

bool has_finite_points(const FoundFace& face) {
  return std::all_of(face.landmarks.begin(), face.landmarks.end(), [](const FacePoint& point) {
    return std::isfinite(point.x) && std::isfinite(point.y);
  });
}

}  // namespace

SelectedFaces select_faces(const std::vector<FoundFace>& found, const FrameSize& face_frame,
                           const FrameSize& source_display) {
  std::vector<FoundFace> usable;
  for (const FoundFace& face : found) {
    const auto cut = cut_to_frame(face.box, face_frame);
    if (!cut || !(face.confidence >= kMinConfidence) || !has_finite_points(face)) continue;
    if (source_display_height(*cut, face_frame, source_display) < kMinFaceHeightPx) continue;
    usable.push_back(
        {.box = *cut, .landmarks = face.landmarks, .confidence = face.confidence});
  }
  std::stable_sort(usable.begin(), usable.end(), [](const FoundFace& left, const FoundFace& right) {
    return left.confidence > right.confidence;
  });

  SelectedFaces selected;
  for (const FoundFace& face : usable) {
    const bool duplicate =
        std::any_of(selected.faces.begin(), selected.faces.end(), [&](const FoundFace& kept) {
          return box_iou(kept.box, face.box) > kDuplicateIou;
        });
    if (!duplicate) selected.faces.push_back(face);
  }
  if (selected.faces.size() > kMaxDetectionsPerFrame) {
    selected.over_cap = selected.faces.size() - kMaxDetectionsPerFrame;
    selected.faces.resize(kMaxDetectionsPerFrame);
  }
  return selected;
}

}  // namespace svp::vision::face_capture
