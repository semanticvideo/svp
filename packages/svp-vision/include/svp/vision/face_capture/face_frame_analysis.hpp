#pragma once

// Every face of one face frame, before its picture is encoded: find
// (YuNet), keep what the policy keeps, line up and describe (SFace), and cut
// the snapshot square out of the same pixels.

#include "svp/vision/face_capture/face_geometry.hpp"
#include "svp/vision/face_capture/face_models.hpp"
#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace svp::vision::face_capture {

// A decoded face frame: tightly packed 8-bit RGB rows, top to bottom.
struct FaceFrameView {
  FrameSize size;
  std::span<const std::uint8_t> rgb;
};

struct FaceFrameAnalysis {
  // Highest confidence first. snapshot_jpeg is empty.
  std::vector<FaceObservation> faces;
  // Parallel to faces: kSnapshotEdgePx x kSnapshotEdgePx packed 8-bit RGB.
  std::vector<std::vector<std::uint8_t>> snapshot_rgb;
  std::size_t detections_over_cap = 0;
};

// `source_display` is the size min_face_height_px is measured in. The result
// depends on the frame, the models and the policy alone. Throws
// FaceCaptureError when a model fails, and std::invalid_argument when the
// pixels do not fill the frame.
[[nodiscard]] FaceFrameAnalysis analyze_face_frame(const FaceModels& models,
                                                   const FaceFrameView& frame,
                                                   const FrameSize& source_display);

}  // namespace svp::vision::face_capture
