#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace svp::audio::signal_health {

struct ClickDetectorSettings {
  // Samples on each side of a candidate left out of its background.
  std::int64_t guard_samples = 0;
  // Samples on each side, beyond the guard, that form the background.
  std::int64_t background_samples = 0;
  // Minimum ratio of the candidate's power to the background mean power.
  double threshold_power_ratio = 0.0;
  // Minimum absolute magnitude of the candidate's second difference.
  double minimum_level_linear = 0.0;
};

// Finds impulsive discontinuities in one channel (Section 10.7): a sample's
// second difference e[n] = x[n] - 2x[n-1] + x[n-2] that is both above the
// minimum level and the threshold ratio above the RMS of e in the background
// spans on either side of the guard. Detections closer than the guard are one
// click, reported at its first detected sample. Each decision waits for the
// candidate's right-hand background, so a click is reported a little after it
// is pushed; the stream's last samples are decided by finish() with the
// background that exists.
class ClickDetector {
 public:
  explicit ClickDetector(const ClickDetectorSettings& settings);

  // Pushes the stream's next sample. Returns the sample index of a click
  // decided by this push.
  [[nodiscard]] std::optional<std::int64_t> push(float sample);
  // Decides the remaining candidates at the end of the stream.
  [[nodiscard]] std::vector<std::int64_t> finish();

 private:
  // The first sample index with a second difference.
  static constexpr std::int64_t kFirstDifferenceIndex = 2;

  [[nodiscard]] double e_at(std::int64_t index) const;
  [[nodiscard]] std::optional<std::int64_t> decide_and_advance();

  ClickDetectorSettings settings_;
  std::vector<double> ring_;
  std::int64_t samples_seen_ = 0;
  double previous_ = 0.0;
  double before_previous_ = 0.0;
  // Newest sample index with a second difference, or -1.
  std::int64_t newest_ = -1;
  std::int64_t candidate_ = kFirstDifferenceIndex;
  double left_sum_ = 0.0;
  std::int64_t left_count_ = 0;
  double right_sum_ = 0.0;
  std::int64_t right_count_ = 0;
  std::optional<std::int64_t> last_detection_;
};

}  // namespace svp::audio::signal_health
