#pragma once

#include "yunet_decoder.hpp"

#include "svp/vision/face_capture/face_frame_analysis.hpp"

#include <vector>

namespace svp::vision::face_capture {

// Every detection with at least kMinConfidence, in face-frame pixels, in the
// detector's order. The boxes are neither cut to the frame nor free of
// duplicates (face_selection.hpp). Throws FaceCaptureError when the model
// fails.
[[nodiscard]] std::vector<FoundFace> find_faces(const FaceModel& detector,
                                                const FaceFrameView& frame);

}  // namespace svp::vision::face_capture
