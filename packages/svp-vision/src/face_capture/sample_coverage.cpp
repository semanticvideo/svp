#include "sample_coverage.hpp"

#include <algorithm>

namespace svp::vision::face_capture {

SampleCoverage::SampleCoverage(const FaceSamplingPlan& plan, const std::vector<FaceShot>& shots)
    : plan_(plan), sample_examined_(plan.samples.size()), shot_examined_(shots.size()) {}

void SampleCoverage::mark_examined(std::size_t sample, std::size_t shot) {
  sample_examined_[sample] = true;
  shot_examined_[shot] = true;
}

void SampleCoverage::describe(FaceCaptureResult& result) const {
  const auto count = [](const std::vector<bool>& flags, bool value) {
    return static_cast<std::size_t>(std::count(flags.begin(), flags.end(), value));
  };
  result.samples_planned = sample_examined_.size();
  result.samples_examined = count(sample_examined_, true);
  result.shots_without_sample = count(shot_examined_, false);
  bool covered = true;
  for (std::size_t sample = 0; sample < sample_examined_.size(); ++sample) {
    const std::int64_t time = plan_.samples[sample].timestamp_us;
    if (covered && !sample_examined_[sample]) {
      result.uncovered_spans.push_back({.start_us = time, .end_us = plan_.duration_us});
    } else if (!covered && sample_examined_[sample]) {
      result.uncovered_spans.back().end_us = time;
    }
    covered = sample_examined_[sample];
  }
}

}  // namespace svp::vision::face_capture
