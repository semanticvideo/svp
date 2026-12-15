#pragma once

#include "face_capture/face_check.hpp"
#include "face_capture/face_records.hpp"
#include "svp/vision/face_capture/face_capture_parameters.hpp"

#include <span>

namespace svp::validation::face_capture {

// Checks every snapshot record: that each appearance has the pictures of its
// most confident detections, in rank order, of the policy's size, at the
// path its ID gives, cut where the policy cuts them (RC2 §13.5.2
// Snapshots). The picture files are checked by snapshot_file_check.hpp.
//
// landmarks_px cannot be checked beyond its schema: the detector's points
// are recorded nowhere else.
void check_snapshots(const FaceCheck& check, std::span<const AppearanceRecord> appearances,
                     const svp::vision::face_capture::FaceCaptureParameters* parameters);

}  // namespace svp::validation::face_capture
