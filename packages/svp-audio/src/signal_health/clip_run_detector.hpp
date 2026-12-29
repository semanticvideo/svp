#pragma once

#include <cstdint>
#include <optional>

namespace svp::audio::signal_health {

// A run of consecutive samples of one channel at or near full scale.
struct ClipRun {
  std::int64_t first_frame = 0;
  std::int64_t length = 0;
};

// Follows one channel sample by sample and reports each clipped run once it
// ends. Runs shorter than the policy minimum are not reported.
class ClipRunDetector {
 public:
  ClipRunDetector(double clip_level_linear, std::int64_t minimum_run_samples);

  // `frame` is the sample's index in the stream, strictly increasing.
  [[nodiscard]] std::optional<ClipRun> push(std::int64_t frame, float sample);
  // Ends a run still open at the end of the stream.
  [[nodiscard]] std::optional<ClipRun> finish();

 private:
  [[nodiscard]] std::optional<ClipRun> close_run();

  double clip_level_linear_;
  std::int64_t minimum_run_samples_;
  std::int64_t run_first_frame_ = 0;
  std::int64_t run_length_ = 0;
};

}  // namespace svp::audio::signal_health
