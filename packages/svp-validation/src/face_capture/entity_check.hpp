#pragma once

#include "face_capture/face_check.hpp"
#include "face_capture/face_records.hpp"

#include <span>

namespace svp::validation::face_capture {

// Checks that appearances and the declared face entities and tracks belong
// to each other one to one and agree (RC2 §13.5.1 rules 1 and 8), and that
// no region, mask or relationship names a face entity or track, except the
// link from a face entity's primary crop embedding (rule 9).
// A face entity has no depth record to look for: depth records name none.
void check_entities(const FaceCheck& check, std::span<const AppearanceRecord> appearances);

}  // namespace svp::validation::face_capture
