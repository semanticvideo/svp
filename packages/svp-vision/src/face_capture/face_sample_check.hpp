#pragma once

#include "svp/vision/face_capture/face_window_outcome.hpp"

namespace svp::vision::face_capture {

// Throws FaceCaptureError for a sample no face analysis can have produced:
// too many faces or faces out of order, a box outside the frame, numbers
// that are none, a matcher vector of another length or scale, or a missing
// or oversized picture. Samples may come from another machine.
void require_well_formed(const FaceSampleOutcome& sample, const FrameSize& face_frame);

}  // namespace svp::vision::face_capture
