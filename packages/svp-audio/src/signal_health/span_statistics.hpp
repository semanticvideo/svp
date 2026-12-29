#pragma once

#include "svp/audio/signal_health_analyzer.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace svp::audio::signal_health {

// Level, offset, and correlation statistics of a span of samples. Windows are
// measured in two passes (mean, then centered sums) and merged into the stream
// total with the pairwise update of Chan et al., so a large DC offset cannot
// cancel the variance that correlation is computed from.
struct SpanStatistics {
  std::int64_t frames = 0;
  // Largest sample magnitude of any channel.
  double peak = 0.0;
  std::vector<double> mean;
  // Centered sum of squares per channel.
  std::vector<double> centered_squares;
  // Centered sum of products per channel pair, in ChannelPairCorrelations order.
  std::vector<double> centered_products;
  // A channel whose smallest and largest sample are equal is constant: its
  // correlation is unmeasurable, decided exactly rather than by a threshold.
  std::vector<float> minimum;
  std::vector<float> maximum;
};

// Measures planar samples, one vector per channel, all the same length. The
// result is sized for the channel count even when the span is empty.
[[nodiscard]] SpanStatistics measure_span(
    const std::vector<std::vector<float>>& channel_samples);

// Adds `part` to `total`. An empty `total` takes `part` as is.
void merge_span(SpanStatistics& total, const SpanStatistics& part);

// Mean per channel at the stored resolution; nullopt for a span without samples.
[[nodiscard]] std::vector<std::optional<double>> dc_offsets(const SpanStatistics& span);

[[nodiscard]] ChannelPairCorrelations channel_pair_correlations(
    const SpanStatistics& span);

// Peak magnitude as dBFS at the stored resolution; nullopt for zero.
[[nodiscard]] std::optional<double> peak_dbfs(double linear_peak);

}  // namespace svp::audio::signal_health
