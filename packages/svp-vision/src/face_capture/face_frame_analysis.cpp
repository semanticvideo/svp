#include "svp/vision/face_capture/face_frame_analysis.hpp"

#include "face_finder.hpp"
#include "face_matcher.hpp"
#include "face_selection.hpp"
#include "snapshot_cut.hpp"

#include <stdexcept>

namespace svp::vision::face_capture {
namespace {

void require_whole_frame(const FaceFrameView& frame, const FrameSize& source_display) {
  if (frame.size.width <= 0 || frame.size.height <= 0 || source_display.width <= 0 ||
      source_display.height <= 0) {
    throw std::invalid_argument("face capture needs a positive frame size");
  }
  constexpr std::size_t kBytesPerPixel = 3;
  if (frame.rgb.size() !=
      static_cast<std::size_t>(frame.size.width) * frame.size.height * kBytesPerPixel) {
    throw std::invalid_argument("the pixels do not fill the face frame");
  }
}

}  // namespace

FaceFrameAnalysis analyze_face_frame(const FaceModels& models, const FaceFrameView& frame,
                                     const FrameSize& source_display) {
  require_whole_frame(frame, source_display);
  const SelectedFaces selected =
      select_faces(find_faces(models.detector, frame), frame.size, source_display);

  FaceFrameAnalysis analysis;
  analysis.detections_over_cap = selected.over_cap;
  for (const FoundFace& face : selected.faces) {
    const auto lined_up = line_up_face(frame, face.landmarks);
    if (!lined_up) continue;
    analysis.faces.push_back({.box = face.box,
                              .confidence = face.confidence,
                              .landmarks = face.landmarks,
                              .matcher_vector = describe_face(models.matcher, *lined_up),
                              .snapshot_jpeg = {}});
    analysis.snapshot_rgb.push_back(cut_snapshot(frame, snapshot_square(face.box)));
  }
  return analysis;
}

}  // namespace svp::vision::face_capture
