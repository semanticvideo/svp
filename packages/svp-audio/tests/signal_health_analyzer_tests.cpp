// SVP RC2 Section 10.7: the signal-health detectors on synthetic audio whose
// clipping, clicks, DC offset, and channel phase are known by construction.

#include "svp/audio/signal_health_analyzer.hpp"
#include "svp/audio/signal_health_policy.hpp"
#include "svp/audio/signal_health_records.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

namespace policy = svp::audio::signal_health_policy;
using svp::audio::SignalHealthMeasurement;

constexpr double kPi = 3.14159265358979323846;
constexpr std::int32_t kRate = 48000;
// Samples in one 400 ms window at kRate.
constexpr std::int64_t kWindowFrames = 19200;
// A 400 Hz tone completes whole cycles in every window at kRate, so its mean
// and its product with another whole-cycle tone are exactly zero per window.
constexpr double kToneHz = 400.0;
constexpr double kOtherToneHz = 1000.0;
// A 100 Hz tone also completes whole cycles per window, and its clipped
// plateaus outlast the click background span.
constexpr double kLowToneHz = 100.0;

class Signal {
 public:
  Signal(std::int32_t channels, std::int64_t frames)
      : channels_(channels),
        frames_(frames),
        pcm_(static_cast<std::size_t>(channels * frames), 0.0F) {}

  float& at(std::int64_t frame, std::int32_t channel) {
    return pcm_[static_cast<std::size_t>(frame * channels_ + channel)];
  }

  void add_tone(std::int32_t channel, double hz, double amplitude) {
    for (std::int64_t n = 0; n < frames_; ++n) {
      at(n, channel) += static_cast<float>(
          amplitude * std::sin(2.0 * kPi * hz * static_cast<double>(n) / kRate));
    }
  }

  void fill(std::int32_t channel, std::int64_t first, std::int64_t count, float value) {
    for (std::int64_t n = first; n < first + count; ++n) {
      at(n, channel) = value;
    }
  }

  [[nodiscard]] SignalHealthMeasurement measure(std::int64_t start_offset_us = 0) const {
    return svp::audio::measure_signal_health_pcm(pcm_.data(), frames_, channels_, kRate,
                                                 start_offset_us, "astream_0001");
  }

 private:
  std::int32_t channels_;
  std::int64_t frames_;
  std::vector<float> pcm_;
};

bool near(double actual, double expected, double tolerance) {
  return std::fabs(actual - expected) <= tolerance;
}

void clipped_runs_are_counted_at_the_rails_only() {
  Signal signal(2, 2 * kWindowFrames);
  signal.add_tone(0, kToneHz, 0.5);
  signal.add_tone(1, kToneHz, 0.5);
  // Counted: ten samples at the positive rail, and three at the largest
  // positive 16-bit sample.
  signal.fill(0, 1000, 10, 1.0F);
  signal.fill(0, 9000, 3, 32767.0F / 32768.0F);
  // Not counted: two samples at the negative rail, and a long run at a
  // -0.04 dBFS limiter ceiling.
  signal.fill(0, 5000, 2, -1.0F);
  signal.fill(1, 12000, 50, 0.995F);
  // Counted: a run on the other channel across the window boundary, five
  // samples on each side.
  signal.fill(1, kWindowFrames - 5, 10, -1.0F);

  const SignalHealthMeasurement result = signal.measure();
  assert(result.windows.size() == 2);
  assert(result.windows[0].clip_run_count == 3);
  assert(result.windows[0].clipped_sample_count == 10 + 3 + 5);
  assert(result.windows[1].clip_run_count == 0);
  assert(result.windows[1].clipped_sample_count == 5);
  assert(result.summary.clip_run_count == 3);
  assert(result.summary.clipped_sample_count == 23);
  assert(result.windows[0].sample_peak_dbfs == 0.0);
}

void impulses_and_steps_are_clicks_and_tones_and_noise_are_not() {
  // A clean tone and dense full-band noise hold no click.
  Signal clean(1, 5 * kWindowFrames);
  clean.add_tone(0, kToneHz, 0.3);
  std::uint32_t state = 12345;
  for (std::int64_t n = 0; n < 5 * kWindowFrames; ++n) {
    state = state * 1664525U + 1013904223U;
    clean.at(n, 0) += static_cast<float>((static_cast<double>(state) / 4294967296.0 - 0.5) * 0.4);
  }
  assert(clean.measure().summary.click_count == 0);

  Signal clicks(1, 2 * kWindowFrames);
  clicks.add_tone(0, kToneHz, 0.3);
  clicks.at(4000, 0) += 0.2F;   // one-sample impulse
  clicks.at(10000, 0) += 0.2F;  // two impulses inside the guard: one click
  clicks.at(10002, 0) += 0.2F;
  for (std::int64_t n = 30000; n < 2 * kWindowFrames; ++n) {
    clicks.at(n, 0) += 0.2F;    // a step that stays
  }
  const SignalHealthMeasurement result = clicks.measure();
  assert(result.windows[0].click_count == 2);
  assert(result.windows[1].click_count == 1);
  assert(result.summary.click_count == 3);
}

void corners_of_clipped_runs_are_clipping_not_clicks() {
  // A low tone driven 3.5 dB past full scale and clipped: every half cycle is
  // a clipped run longer than a click's background span, so its sharp corners
  // stand out from it, and they are reported as clipping, not as clicks.
  Signal signal(1, kWindowFrames);
  for (std::int64_t n = 0; n < kWindowFrames; ++n) {
    const double value =
        1.5 * std::sin(2.0 * kPi * kLowToneHz * static_cast<double>(n) / kRate);
    signal.at(n, 0) = static_cast<float>(std::clamp(value, -1.0, 1.0));
  }
  const SignalHealthMeasurement result = signal.measure();
  // 40 whole cycles, each with a positive and a negative run.
  assert(result.summary.clip_run_count == 80);
  assert(result.summary.click_count == 0);
}

void clicks_out_of_silence_need_the_minimum_level() {
  Signal silence(1, kWindowFrames);
  silence.at(1000, 0) = 0.01F;     // -40 dBFS: a click
  silence.at(10000, 0) = 0.0001F;  // -80 dBFS: below the minimum level
  assert(silence.measure().summary.click_count == 1);
}

void dc_offset_is_the_signed_mean_of_each_channel() {
  Signal signal(2, kWindowFrames);
  signal.add_tone(0, kToneHz, 0.5);
  signal.add_tone(1, kToneHz, 0.5);
  for (std::int64_t n = 0; n < kWindowFrames; ++n) {
    signal.at(n, 0) += 0.25F;
    signal.at(n, 1) -= 0.1F;
  }
  const SignalHealthMeasurement result = signal.measure();
  const auto& dc = result.windows[0].dc_offset;
  assert(dc.size() == 2);
  assert(dc[0].has_value() && near(*dc[0], 0.25, policy::kRatioResolution));
  assert(dc[1].has_value() && near(*dc[1], -0.1, policy::kRatioResolution));
  assert(result.summary.dc_offset[0].has_value() &&
         near(*result.summary.dc_offset[0], 0.25, policy::kRatioResolution));
}

void correlation_shows_polarity_and_independence() {
  Signal inverted(2, kWindowFrames);
  inverted.add_tone(0, kToneHz, 0.5);
  inverted.add_tone(1, kToneHz, -0.5);
  const auto inverted_result = inverted.measure();
  assert(inverted_result.windows[0].inter_channel_correlation.has_value());
  assert((*inverted_result.windows[0].inter_channel_correlation)[0] == -1.0);
  assert((*inverted_result.summary.inter_channel_correlation)[0] == -1.0);

  Signal identical(2, kWindowFrames);
  identical.add_tone(0, kToneHz, 0.5);
  identical.add_tone(1, kToneHz, 0.25);
  assert((*identical.measure().windows[0].inter_channel_correlation)[0] == 1.0);

  // Three channels: pairs (0,1), (0,2), (1,2). Channel 2 is silent, so its
  // pairs are unmeasurable; whole-cycle tones of different pitch are
  // uncorrelated.
  Signal three(3, kWindowFrames);
  three.add_tone(0, kToneHz, 0.5);
  three.add_tone(1, kOtherToneHz, 0.5);
  const auto pairs = *three.measure().windows[0].inter_channel_correlation;
  assert(pairs.size() == 3);
  assert(pairs[0].has_value() && near(*pairs[0], 0.0, policy::kRatioResolution));
  assert(!pairs[1].has_value());
  assert(!pairs[2].has_value());

  Signal mono(1, kWindowFrames);
  mono.add_tone(0, kToneHz, 0.5);
  const auto mono_result = mono.measure();
  assert(!mono_result.windows[0].inter_channel_correlation.has_value());
  assert(!mono_result.summary.inter_channel_correlation.has_value());
}

void peaks_edges_and_silence_are_measured_not_invented() {
  // Signal from the first sample, then the last 20 ms digitally silent.
  Signal signal(1, kWindowFrames + kWindowFrames / 2);
  signal.add_tone(0, kToneHz, 0.5);
  signal.fill(0, kWindowFrames + kWindowFrames / 2 - 960, 960, 0.0F);
  const SignalHealthMeasurement result = signal.measure();
  assert(result.windows.size() == 2);
  assert(result.windows[1].end_us == 600000);
  assert(near(*result.windows[0].sample_peak_dbfs, -6.02, policy::kLevelResolutionDb));
  assert(result.summary.start_edge_peak_dbfs.has_value());
  assert(!result.summary.end_edge_peak_dbfs.has_value());

  Signal silence(2, kWindowFrames);
  const SignalHealthMeasurement quiet = silence.measure();
  assert(!quiet.windows[0].sample_peak_dbfs.has_value());
  assert(!quiet.summary.sample_peak_dbfs.has_value());
  assert(!(*quiet.windows[0].inter_channel_correlation)[0].has_value());
  assert(quiet.windows[0].dc_offset[0] == 0.0);
}

void audio_before_the_origin_counts_only_in_the_summary() {
  // The stream starts 400 ms before the presentation origin: its first window
  // has no record, but a clipped run inside it still counts in the summary.
  Signal signal(1, 2 * kWindowFrames);
  signal.add_tone(0, kToneHz, 0.5);
  signal.fill(0, 100, 5, 1.0F);
  const SignalHealthMeasurement result = signal.measure(-400000);
  assert(result.windows.size() == 1);
  assert(result.windows[0].start_us == 0);
  assert(result.windows[0].clip_run_count == 0);
  assert(result.summary.clip_run_count == 1);
  assert(result.summary.clipped_sample_count == 5);
}

nlohmann::json read_json(const std::filesystem::path& path) {
  std::ifstream input(path);
  assert(input);
  return nlohmann::json::parse(input);
}

void detector_policy_matches_the_summary_schema() {
  const auto schema = read_json(std::filesystem::path(SVP_REPO_ROOT) / "spec" / "schemas" /
                                "signal-health-summary.schema.json");
  const nlohmann::json policy_json = svp::audio::signal_health_detector_policy_to_json();
  const auto& fields = schema.at("properties").at("detector_policy").at("properties");
  assert(fields.size() == policy_json.size());
  for (const auto& [key, value] : policy_json.items()) {
    const auto& allowed = fields.at(key).at("enum");
    assert(allowed.size() == 1);
    assert(allowed[0] == value);
  }
  assert(schema.at("properties").at("window_us").at("enum")[0] == policy::kWindowDurationUs);
}

}  // namespace

int main() {
  clipped_runs_are_counted_at_the_rails_only();
  impulses_and_steps_are_clicks_and_tones_and_noise_are_not();
  corners_of_clipped_runs_are_clipping_not_clicks();
  clicks_out_of_silence_need_the_minimum_level();
  dc_offset_is_the_signed_mean_of_each_channel();
  correlation_shows_polarity_and_independence();
  peaks_edges_and_silence_are_measured_not_invented();
  audio_before_the_origin_counts_only_in_the_summary();
  detector_policy_matches_the_summary_schema();
  std::cout << "signal health analyzer tests passed\n";
  return 0;
}
