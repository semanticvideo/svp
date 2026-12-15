#pragma once

#include "face_capture/face_check.hpp"
#include "face_capture/face_records.hpp"

#include <span>

namespace svp::validation::face_capture {

// Checks the files of entities/face_snapshots/ against the snapshot records
// (RC2 §23.7 rule 5): each belongs to exactly one record, has its length and
// digest, and is a plain JPEG of the policy's form. A file is read only when
// the length the record gives and the length it has are both within
// max_snapshot_bytes.
void check_snapshot_files(const FaceCheck& check, std::span<const AppearanceRecord> appearances);

}  // namespace svp::validation::face_capture
