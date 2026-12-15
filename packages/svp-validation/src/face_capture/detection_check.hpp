#pragma once

#include "face_capture/face_check.hpp"
#include "face_capture/face_records.hpp"
#include "face_capture/sample_coverage.hpp"
#include "svp/vision/face_capture/face_capture_parameters.hpp"

#include <span>

namespace svp::validation::face_capture {

// Checks every detection: its frame, its time against the sampling plan, its
// boxes, the limits of the policy on one frame, and that detections of one
// appearance could have been linked (RC2 §13.5.1 rules 3 to 5 and §13.5.2).
// `parameters` and `coverage` are nullptr when the package does not give
// them, which is reported elsewhere; what needs them is then not checked.
void check_detections(const FaceCheck& check, std::span<const AppearanceRecord> appearances,
                      const svp::vision::face_capture::FaceCaptureParameters* parameters,
                      const SampleCoverage* coverage);

}  // namespace svp::validation::face_capture
