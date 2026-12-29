#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace svp::audio {

// Inter-channel correlation coefficients for each channel pair (i, j), i < j,
// in the order (0,1), (0,2), ..., (0,N-1), (1,2), ... An element is nullopt
// when either channel is constant over the span; the whole list is nullopt for
// a mono stream.
using ChannelPairCorrelations = std::optional<std::vector<std::optional<double>>>;

// One 400 ms window of SVP RC2 Section 10.7 observations.
struct SignalHealthWindowRecord {
  std::int64_t index = 0;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  // Largest sample magnitude of any channel; nullopt for digital silence.
  std::optional<double> sample_peak_dbfs;
  // Samples of the window, over all channels, inside a clipped run.
  std::int64_t clipped_sample_count = 0;
  // Clipped runs whose first sample lies in the window.
  std::int64_t clip_run_count = 0;
  // Clicks whose first detected sample lies in the window.
  std::int64_t click_count = 0;
  // Mean sample value per channel, as a fraction of full scale. An element is
  // nullopt only for a span with no samples.
  std::vector<std::optional<double>> dc_offset;
  ChannelPairCorrelations inter_channel_correlation;
};

// The same observations over every sample of the stream, including samples
// before the presentation origin that have no window record.
struct SignalHealthStreamSummary {
  std::string target_id;
  std::optional<double> sample_peak_dbfs;
  std::int64_t clipped_sample_count = 0;
  std::int64_t clip_run_count = 0;
  std::int64_t click_count = 0;
  std::vector<std::optional<double>> dc_offset;
  ChannelPairCorrelations inter_channel_correlation;
  // Sample peak over the first and last edge span of the stream.
  std::optional<double> start_edge_peak_dbfs;
  std::optional<double> end_edge_peak_dbfs;
  std::int32_t channels = 0;
  std::int32_t sample_rate = 0;
};

struct SignalHealthMeasurement {
  std::vector<SignalHealthWindowRecord> windows;
  SignalHealthStreamSummary summary;
};

// Pure analysis core: measures interleaved float PCM at the stream's native
// rate and channel layout under the signal_health_policy constants.
[[nodiscard]] SignalHealthMeasurement measure_signal_health_pcm(
    const float* interleaved_pcm,
    std::int64_t frame_count,
    std::int32_t channels,
    std::int32_t sample_rate,
    std::int64_t stream_start_offset_us,
    const std::string& target_id);

// Decodes an audio file to float PCM through ffmpeg and measures it. The file
// keeps its native sample rate and channel layout.
[[nodiscard]] SignalHealthMeasurement measure_signal_health(
    const std::filesystem::path& ffmpeg_path,
    const std::filesystem::path& audio_path,
    std::int64_t stream_start_offset_us,
    std::int32_t sample_rate,
    std::int32_t channels,
    const std::string& target_id);

}  // namespace svp::audio
