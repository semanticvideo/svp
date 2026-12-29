#include "svp/audio/signal_health_analyzer.hpp"

#include "float_pcm_decode.hpp"
#include "signal_health/click_detector.hpp"
#include "signal_health/clip_run_detector.hpp"
#include "signal_health/span_statistics.hpp"
#include "svp/audio/signal_health_policy.hpp"
#include "svp/media/canonical_timing.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace svp::audio {
namespace {

namespace policy = signal_health_policy;
using signal_health::ClickDetector;
using signal_health::ClickDetectorSettings;
using signal_health::ClipRun;
using signal_health::ClipRunDetector;
using signal_health::SpanStatistics;

constexpr std::int64_t kMicrosecondsPerSecond = 1000000;
// e[n] reads x[n-2] through x[n], so it reaches two samples past a run.
constexpr std::int64_t kSecondDifferenceReach = 2;

double amplitude_from_db(double db) {
  return std::pow(10.0, db / 20.0);
}

double power_ratio_from_db(double db) {
  return std::pow(10.0, db / 10.0);
}

// Whole samples needed to cover a duration at a rate, never fewer than one.
std::int64_t samples_covering(std::int64_t duration_us, std::int32_t sample_rate) {
  const std::int64_t numerator = duration_us * sample_rate;
  return std::max<std::int64_t>(
      1, (numerator + kMicrosecondsPerSecond - 1) / kMicrosecondsPerSecond);
}

ClickDetectorSettings click_settings(std::int32_t sample_rate) {
  ClickDetectorSettings settings;
  settings.guard_samples = policy::kClickGuardSamples;
  settings.background_samples =
      samples_covering(policy::kClickBackgroundSpanUs, sample_rate);
  settings.threshold_power_ratio = power_ratio_from_db(policy::kClickThresholdDb);
  settings.minimum_level_linear = amplitude_from_db(policy::kClickMinimumLevelDbfs);
  return settings;
}

// Incremental analyzer on the loudness and spectrum window grid. Every window
// stays in `records_` until the end, including those before the presentation
// origin, so runs and clicks decided late are attributed to the window that
// holds their first sample.
class SignalHealthEngine {
 public:
  SignalHealthEngine(std::int32_t channels, std::int32_t sample_rate,
                     std::int64_t stream_start_offset_us)
      : channels_(channels),
        sample_rate_(sample_rate),
        stream_start_offset_us_(stream_start_offset_us),
        window_samples_(static_cast<std::size_t>(channels)),
        stream_statistics_(signal_health::measure_span(window_samples_)),
        edge_frames_(samples_covering(policy::kEdgeDurationUs, sample_rate)),
        end_edge_peaks_(static_cast<std::size_t>(edge_frames_), 0.0) {
    const double clip_level = amplitude_from_db(policy::kClipLevelDbfs);
    const ClickDetectorSettings clicks = click_settings(sample_rate);
    for (std::int32_t ch = 0; ch < channels_; ++ch) {
      clip_detectors_.emplace_back(clip_level, policy::kClipMinimumRunSamples);
      click_detectors_.emplace_back(clicks);
    }
    clip_runs_by_channel_.resize(static_cast<std::size_t>(channels_));
    clicks_by_channel_.resize(static_cast<std::size_t>(channels_));
    open_window();
  }

  void accept(const float* interleaved_pcm, std::int64_t frame_count) {
    for (std::int64_t frame = 0; frame < frame_count; ++frame) {
      const float* samples = interleaved_pcm + frame * channels_;
      double frame_peak = 0.0;
      for (std::int32_t ch = 0; ch < channels_; ++ch) {
        const auto channel = static_cast<std::size_t>(ch);
        const float sample = samples[ch];
        window_samples_[channel].push_back(sample);
        frame_peak = std::max(frame_peak, std::fabs(static_cast<double>(sample)));
        if (const auto run = clip_detectors_[channel].push(next_frame_, sample)) {
          record_clip_run(*run, channel);
        }
        if (const auto click = click_detectors_[channel].push(sample)) {
          clicks_by_channel_[channel].push_back(*click);
        }
      }
      if (next_frame_ < edge_frames_) {
        start_edge_peak_ = std::max(start_edge_peak_, frame_peak);
      }
      end_edge_peaks_[static_cast<std::size_t>(next_frame_ % edge_frames_)] = frame_peak;
      next_frame_ += 1;
      if (next_frame_ == window_end_frame(window_index())) {
        close_window(false);
        open_window();
      }
    }
  }

  SignalHealthMeasurement finish(const std::string& target_id) {
    for (std::int32_t ch = 0; ch < channels_; ++ch) {
      const auto channel = static_cast<std::size_t>(ch);
      if (const auto run = clip_detectors_[channel].finish()) {
        record_clip_run(*run, channel);
      }
      for (const std::int64_t click : click_detectors_[channel].finish()) {
        clicks_by_channel_[channel].push_back(click);
      }
      record_clicks_away_from_clipping(channel);
    }
    if (!window_samples_[0].empty()) {
      close_window(true);
    } else {
      // The open window holds no samples, so nothing was attributed to it.
      records_.pop_back();
      window_start_frames_.pop_back();
    }

    SignalHealthMeasurement measurement;
    for (SignalHealthWindowRecord& record : records_) {
      // The canonical timeline is non-negative: audio before the presentation
      // origin has no representable window, though the summary still counts it.
      if (record.start_us >= 0) {
        measurement.windows.push_back(std::move(record));
      }
    }

    SignalHealthStreamSummary& summary = measurement.summary;
    summary.target_id = target_id;
    summary.channels = channels_;
    summary.sample_rate = sample_rate_;
    summary.sample_peak_dbfs = signal_health::peak_dbfs(stream_statistics_.peak);
    summary.clipped_sample_count = clipped_samples_total_;
    summary.clip_run_count = clip_runs_total_;
    summary.click_count = clicks_total_;
    summary.dc_offset = signal_health::dc_offsets(stream_statistics_);
    summary.inter_channel_correlation =
        signal_health::channel_pair_correlations(stream_statistics_);
    if (next_frame_ > 0) {
      summary.start_edge_peak_dbfs = signal_health::peak_dbfs(start_edge_peak_);
      summary.end_edge_peak_dbfs = signal_health::peak_dbfs(
          *std::max_element(end_edge_peaks_.begin(), end_edge_peaks_.end()));
    }
    return measurement;
  }

 private:
  [[nodiscard]] std::int64_t window_index() const {
    return static_cast<std::int64_t>(records_.size()) - 1;
  }

  // Window sample boundaries are rounded from the microsecond grid per index,
  // exactly as the spectrum layer does, so the layers never drift apart.
  [[nodiscard]] std::int64_t window_end_frame(std::int64_t index) const {
    return svp::media::round_half_to_even(
        (index + 1) * policy::kWindowDurationUs * sample_rate_,
        kMicrosecondsPerSecond);
  }

  [[nodiscard]] std::size_t window_of_frame(std::int64_t frame) const {
    const auto after = std::upper_bound(window_start_frames_.begin(),
                                        window_start_frames_.end(), frame);
    return static_cast<std::size_t>(after - window_start_frames_.begin()) - 1;
  }

  void open_window() {
    SignalHealthWindowRecord record;
    record.index = static_cast<std::int64_t>(records_.size());
    record.start_us =
        stream_start_offset_us_ + record.index * policy::kWindowDurationUs;
    records_.push_back(std::move(record));
    window_start_frames_.push_back(next_frame_);
  }

  void close_window(bool final_partial) {
    SignalHealthWindowRecord& record = records_.back();
    const std::int64_t window_end_us = svp::media::round_half_to_even(
        next_frame_ * kMicrosecondsPerSecond, sample_rate_);
    record.end_us = final_partial ? stream_start_offset_us_ + window_end_us
                                  : record.start_us + policy::kWindowDurationUs;

    const SpanStatistics window = signal_health::measure_span(window_samples_);
    record.sample_peak_dbfs = signal_health::peak_dbfs(window.peak);
    record.dc_offset = signal_health::dc_offsets(window);
    record.inter_channel_correlation =
        signal_health::channel_pair_correlations(window);
    signal_health::merge_span(stream_statistics_, window);
    for (auto& channel : window_samples_) {
      channel.clear();
    }
  }

  // A run is one run of the window holding its first sample; its samples count
  // in whichever windows they fall.
  void record_clip_run(const ClipRun& run, std::size_t channel) {
    clip_runs_by_channel_[channel].push_back(run);
    clip_runs_total_ += 1;
    clipped_samples_total_ += run.length;
    std::size_t window = window_of_frame(run.first_frame);
    records_[window].clip_run_count += 1;
    std::int64_t frame = run.first_frame;
    const std::int64_t end = run.first_frame + run.length;
    while (frame < end) {
      const std::int64_t window_end =
          window + 1 < window_start_frames_.size()
              ? window_start_frames_[window + 1]
              : end;
      const std::int64_t stop = std::min(end, window_end);
      records_[window].clipped_sample_count += stop - frame;
      frame = stop;
      window += 1;
    }
  }

  // The corners of a clipped run are discontinuities that the clipping
  // observation already reports, so a click whose first candidate lies within
  // the guard of a clipped run of its channel, or within the two samples the
  // second difference reaches past the run, is not counted.
  void record_clicks_away_from_clipping(std::size_t channel) {
    const std::vector<ClipRun>& runs = clip_runs_by_channel_[channel];
    std::size_t next_run = 0;
    for (const std::int64_t frame : clicks_by_channel_[channel]) {
      while (next_run < runs.size() &&
             runs[next_run].first_frame + runs[next_run].length - 1 +
                     kSecondDifferenceReach + policy::kClickGuardSamples <
                 frame) {
        next_run += 1;
      }
      if (next_run < runs.size() &&
          runs[next_run].first_frame - policy::kClickGuardSamples <= frame) {
        continue;
      }
      clicks_total_ += 1;
      records_[window_of_frame(frame)].click_count += 1;
    }
  }

  std::int32_t channels_;
  std::int32_t sample_rate_;
  std::int64_t stream_start_offset_us_;
  std::int64_t next_frame_ = 0;
  std::vector<std::vector<float>> window_samples_;
  std::vector<SignalHealthWindowRecord> records_;
  std::vector<std::int64_t> window_start_frames_;
  SpanStatistics stream_statistics_;
  std::vector<ClipRunDetector> clip_detectors_;
  std::vector<ClickDetector> click_detectors_;
  // Per channel, in stream order, until the end of the stream decides which
  // clicks touch clipping.
  std::vector<std::vector<ClipRun>> clip_runs_by_channel_;
  std::vector<std::vector<std::int64_t>> clicks_by_channel_;
  std::int64_t clipped_samples_total_ = 0;
  std::int64_t clip_runs_total_ = 0;
  std::int64_t clicks_total_ = 0;
  std::int64_t edge_frames_;
  double start_edge_peak_ = 0.0;
  // Per-frame peaks of the latest edge span, as a ring.
  std::vector<double> end_edge_peaks_;
};

void require_valid_layout(std::int32_t channels, std::int32_t sample_rate) {
  if (channels <= 0) {
    throw std::invalid_argument("signal health measurement requires at least one channel");
  }
  if (sample_rate <= 0) {
    throw std::invalid_argument("signal health measurement requires a positive sample rate");
  }
}

}  // namespace

SignalHealthMeasurement measure_signal_health_pcm(const float* interleaved_pcm,
                                                  std::int64_t frame_count,
                                                  std::int32_t channels,
                                                  std::int32_t sample_rate,
                                                  std::int64_t stream_start_offset_us,
                                                  const std::string& target_id) {
  require_valid_layout(channels, sample_rate);
  SignalHealthEngine engine(channels, sample_rate, stream_start_offset_us);
  engine.accept(interleaved_pcm, frame_count);
  return engine.finish(target_id);
}

SignalHealthMeasurement measure_signal_health(const std::filesystem::path& ffmpeg_path,
                                              const std::filesystem::path& audio_path,
                                              std::int64_t stream_start_offset_us,
                                              std::int32_t sample_rate,
                                              std::int32_t channels,
                                              const std::string& target_id) {
  require_valid_layout(channels, sample_rate);
  SignalHealthEngine engine(channels, sample_rate, stream_start_offset_us);
  decode_float_pcm(ffmpeg_path, audio_path, channels, "signal health",
                   [&engine](const float* pcm, std::int64_t frames) {
                     engine.accept(pcm, frames);
                   });
  return engine.finish(target_id);
}

}  // namespace svp::audio
