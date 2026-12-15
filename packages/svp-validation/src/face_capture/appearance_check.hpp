#pragma once

#include "face_capture/face_check.hpp"
#include "face_capture/face_records.hpp"
#include "svp/vision/face_capture/face_capture_parameters.hpp"

#include <span>

namespace svp::validation::face_capture {

// Checks every appearance (RC2 §13.5.1): its number and the order, its shot,
// its times, and that it lists its detections and snapshots. `parameters` is
// nullptr when the package does not give the sample interval.
void check_appearances(const FaceCheck& check, std::span<const AppearanceRecord> appearances,
                       const svp::vision::face_capture::FaceCaptureParameters* parameters);

}  // namespace svp::validation::face_capture
