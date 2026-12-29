#include "clip_run_detector.hpp"

#include <cmath>

namespace svp::audio::signal_health {

ClipRunDetector::ClipRunDetector(double clip_level_linear,
                                 std::int64_t minimum_run_samples)
    : clip_level_linear_(clip_level_linear),
      minimum_run_samples_(minimum_run_samples) {}

std::optional<ClipRun> ClipRunDetector::push(std::int64_t frame, float sample) {
  if (std::fabs(static_cast<double>(sample)) >= clip_level_linear_) {
    if (run_length_ == 0) {
      run_first_frame_ = frame;
    }
    run_length_ += 1;
    return std::nullopt;
  }
  return close_run();
}

std::optional<ClipRun> ClipRunDetector::finish() {
  return close_run();
}

std::optional<ClipRun> ClipRunDetector::close_run() {
  const std::int64_t length = run_length_;
  run_length_ = 0;
  if (length < minimum_run_samples_) {
    return std::nullopt;
  }
  return ClipRun{run_first_frame_, length};
}

}  // namespace svp::audio::signal_health
