#include "face_capture/sample_coverage.hpp"

#include <algorithm>

namespace svp::validation::face_capture {

namespace policy = svp::vision::face_capture;

std::optional<SampleCoverage> SampleCoverage::from_spans(const policy::FaceSamplingPlan& plan,
                                                         std::span<const RecordedSpan> spans) {
  std::vector<bool> examined(plan.samples.size(), true);
  std::optional<std::int64_t> last_end_us;
  for (const RecordedSpan& span : spans) {
    const auto first = policy::find_face_sample(plan, span.start_us);
    const auto next = span.end_us == plan.duration_us ? std::optional{plan.samples.size()}
                                                      : policy::find_face_sample(plan, span.end_us);
    if (!first || !next || *first >= *next ||
        (last_end_us.has_value() && span.start_us <= *last_end_us)) {
      return std::nullopt;
    }
    std::fill(examined.begin() + static_cast<std::ptrdiff_t>(*first),
              examined.begin() + static_cast<std::ptrdiff_t>(*next), false);
    last_end_us = span.end_us;
  }
  SampleCoverage coverage(plan);
  coverage.examined_before_.reserve(examined.size() + 1);
  coverage.examined_before_.push_back(0);
  for (const bool one : examined) {
    coverage.examined_before_.push_back(coverage.examined_before_.back() + (one ? 1 : 0));
  }
  return coverage;
}

std::size_t SampleCoverage::first_sample_at(std::int64_t time_us) const {
  const auto found =
      std::ranges::lower_bound(plan_->samples, time_us, {}, &policy::FaceSample::timestamp_us);
  return static_cast<std::size_t>(found - plan_->samples.begin());
}

bool SampleCoverage::any_examined_in(std::int64_t start_us, std::int64_t end_us) const {
  const std::size_t first = first_sample_at(start_us);
  const std::size_t last = first_sample_at(end_us);
  return last > first && examined_before_[last] > examined_before_[first];
}

}  // namespace svp::validation::face_capture
