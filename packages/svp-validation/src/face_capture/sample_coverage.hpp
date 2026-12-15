#pragma once

// Which planned samples were examined, as the uncovered spans of the face
// capture record tell (RC2 §18.4).

#include "face_capture/capture_record.hpp"
#include "svp/vision/face_capture/face_sampling.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace svp::validation::face_capture {

class SampleCoverage {
 public:
  // nullopt when the spans are not what a capture of this plan records: each
  // runs from a planned sample that was not examined to the next one that
  // was, or to the end of the video, so they are in time order with an
  // examined sample between two of them. `plan` must outlive the result.
  [[nodiscard]] static std::optional<SampleCoverage> from_spans(
      const svp::vision::face_capture::FaceSamplingPlan& plan,
      std::span<const RecordedSpan> spans);

  // `sample` is a position in plan.samples.
  [[nodiscard]] bool examined(std::size_t sample) const {
    return examined_before_[sample + 1] > examined_before_[sample];
  }
  [[nodiscard]] std::size_t examined_count() const { return examined_before_.back(); }
  // Whether an examined sample lies in [start_us, end_us).
  [[nodiscard]] bool any_examined_in(std::int64_t start_us, std::int64_t end_us) const;

 private:
  explicit SampleCoverage(const svp::vision::face_capture::FaceSamplingPlan& plan)
      : plan_(&plan) {}

  // The position of the first planned sample at or after `time_us`.
  [[nodiscard]] std::size_t first_sample_at(std::int64_t time_us) const;

  const svp::vision::face_capture::FaceSamplingPlan* plan_;
  // Element i counts the examined samples before position i.
  std::vector<std::size_t> examined_before_;
};

}  // namespace svp::validation::face_capture
