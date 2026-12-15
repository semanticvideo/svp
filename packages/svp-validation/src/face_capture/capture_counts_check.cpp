#include "face_capture/capture_counts_check.hpp"

#include "svp/vision/face_capture/face_record_names.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace svp::validation::face_capture {
namespace {

namespace policy = svp::vision::face_capture;

void finding(const FaceCheck& check, std::string cause, std::string subject = {}) {
  check.whole_entry(kCodeFaceCaptureState, policy::kFaceCaptureRecordEntry, std::move(cause),
                    std::move(subject));
}

void check_count(const FaceCheck& check, std::string_view field, std::int64_t recorded,
                 std::size_t actual, std::string_view what) {
  if (std::cmp_not_equal(recorded, actual)) {
    finding(check, "the face capture record's " + std::string{field} + " is not " +
                       std::string{what});
  }
}

std::size_t shots_without_sample(const FaceCheck& check, const SampleCoverage& coverage) {
  std::size_t count = 0;
  for (const auto& shot : check.layers.layer(kShotsEntry, "id").records) {
    const auto start_us = json_integer_field(shot.value, "start_us");
    const auto end_us = json_integer_field(shot.value, "end_us");
    if (start_us && end_us && !coverage.any_examined_in(*start_us, *end_us)) ++count;
  }
  return count;
}

}  // namespace

void check_state_agrees(const FaceCheck& check, const CaptureRecord& capture) {
  const CaptureCounts& counts = *capture.counts;
  const bool partial = capture.state == CaptureState::partial;
  if (partial != (counts.samples_examined < counts.samples_planned) ||
      partial == counts.uncovered_spans.empty() ||
      counts.samples_examined > counts.samples_planned) {
    finding(check, "the face capture state disagrees with the samples it examined and the spans "
                   "it left uncovered");
  }
}

std::optional<SampleCoverage> check_sampling(const FaceCheck& check, const CaptureRecord& capture,
                                             const policy::FaceSamplingPlan& plan) {
  const CaptureCounts& counts = *capture.counts;
  if (counts.sample_interval_us != plan.sample_interval_us) {
    finding(check, "the face capture record's sample_interval_us is not that of its sampling "
                   "plan");
  }
  check_count(check, "samples_planned", counts.samples_planned, plan.samples.size(),
              "the number of samples its plan has");

  auto coverage = SampleCoverage::from_spans(plan, counts.uncovered_spans);
  if (!coverage.has_value()) {
    finding(check, "the uncovered spans are not stretches of planned samples in time order");
  } else {
    check_count(check, "samples_examined", counts.samples_examined, coverage->examined_count(),
                "the number of planned samples outside its uncovered spans");
    check_count(check, "shots_without_sample", counts.shots_without_sample,
                shots_without_sample(check, *coverage),
                "the number of shots without an examined sample");
  }
  return coverage;
}

void check_record_counts(const FaceCheck& check, const CaptureCounts& counts,
                         const FaceRecords& faces) {
  check_count(check, "appearance_count", counts.appearance_count, faces.appearance_count,
              "the number of appearance records");
  check_count(check, "detection_count", counts.detection_count, faces.detection_count,
              "the number of detection records");
  check_count(check, "snapshot_count", counts.snapshot_count, faces.snapshot_count,
              "the number of snapshot records");
}

}  // namespace svp::validation::face_capture
