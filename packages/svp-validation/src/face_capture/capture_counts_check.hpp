#pragma once

#include "face_capture/capture_record.hpp"
#include "face_capture/face_check.hpp"
#include "face_capture/face_records.hpp"
#include "face_capture/sample_coverage.hpp"
#include "svp/vision/face_capture/face_sampling.hpp"

#include <optional>

namespace svp::validation::face_capture {

// Checks that the record says `partial` exactly when samples and spans say so
// (RC2 §18.4 rule 1).
void check_state_agrees(const FaceCheck& check, const CaptureRecord& capture);

// Compares the capture record with the sampling plan the processor record
// gives (RC2 §18.4 rule 2). Returns which samples were examined, or
// nullopt, with the reason reported, when the uncovered spans do not tell.
[[nodiscard]] std::optional<SampleCoverage> check_sampling(
    const FaceCheck& check, const CaptureRecord& capture,
    const svp::vision::face_capture::FaceSamplingPlan& plan);

// Compares its record counts with the files (RC2 §18.4 rule 2).
void check_record_counts(const FaceCheck& check, const CaptureCounts& counts,
                         const FaceRecords& faces);

}  // namespace svp::validation::face_capture
