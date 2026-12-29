#include "span_statistics.hpp"

#include "svp/audio/signal_health_policy.hpp"

#include <algorithm>
#include <cmath>

namespace svp::audio::signal_health {
namespace {

namespace policy = svp::audio::signal_health_policy;

// Rounds to a decimal resolution. Dividing the rounded integer by an exact
// power of ten gives the double nearest that decimal, so it prints as written.
double round_to_resolution(double value, double resolution) {
  const double scale = std::round(1.0 / resolution);
  const double rounded = std::round(value * scale) / scale;
  // A value that rounds to zero from below is stored as 0, not -0.
  return rounded == 0.0 ? 0.0 : rounded;
}

std::size_t pair_count(std::size_t channels) {
  return channels * (channels - 1) / 2;
}

}  // namespace

SpanStatistics measure_span(const std::vector<std::vector<float>>& channel_samples) {
  SpanStatistics span;
  const std::size_t channels = channel_samples.size();
  span.frames = channels == 0 ? 0 : static_cast<std::int64_t>(channel_samples[0].size());
  span.mean.assign(channels, 0.0);
  span.centered_squares.assign(channels, 0.0);
  span.centered_products.assign(pair_count(channels), 0.0);
  span.minimum.assign(channels, 0.0F);
  span.maximum.assign(channels, 0.0F);
  if (span.frames == 0) {
    return span;
  }

  for (std::size_t ch = 0; ch < channels; ++ch) {
    const std::vector<float>& samples = channel_samples[ch];
    double sum = 0.0;
    float low = samples[0];
    float high = samples[0];
    for (const float sample : samples) {
      sum += static_cast<double>(sample);
      low = std::min(low, sample);
      high = std::max(high, sample);
    }
    span.mean[ch] = sum / static_cast<double>(span.frames);
    span.minimum[ch] = low;
    span.maximum[ch] = high;
    span.peak = std::max({span.peak, std::fabs(static_cast<double>(low)),
                          std::fabs(static_cast<double>(high))});
    double squares = 0.0;
    for (const float sample : samples) {
      const double centered = static_cast<double>(sample) - span.mean[ch];
      squares += centered * centered;
    }
    span.centered_squares[ch] = squares;
  }

  std::size_t pair = 0;
  for (std::size_t i = 0; i < channels; ++i) {
    for (std::size_t j = i + 1; j < channels; ++j) {
      double products = 0.0;
      for (std::int64_t n = 0; n < span.frames; ++n) {
        const auto k = static_cast<std::size_t>(n);
        products += (static_cast<double>(channel_samples[i][k]) - span.mean[i]) *
                    (static_cast<double>(channel_samples[j][k]) - span.mean[j]);
      }
      span.centered_products[pair++] = products;
    }
  }
  return span;
}

void merge_span(SpanStatistics& total, const SpanStatistics& part) {
  if (part.frames == 0) {
    return;
  }
  if (total.frames == 0) {
    total = part;
    return;
  }
  const double a = static_cast<double>(total.frames);
  const double b = static_cast<double>(part.frames);
  const double n = a + b;
  const std::size_t channels = total.mean.size();
  std::vector<double> delta(channels, 0.0);
  for (std::size_t ch = 0; ch < channels; ++ch) {
    delta[ch] = part.mean[ch] - total.mean[ch];
    total.centered_squares[ch] +=
        part.centered_squares[ch] + delta[ch] * delta[ch] * a * b / n;
    total.mean[ch] += delta[ch] * b / n;
    total.minimum[ch] = std::min(total.minimum[ch], part.minimum[ch]);
    total.maximum[ch] = std::max(total.maximum[ch], part.maximum[ch]);
  }
  std::size_t pair = 0;
  for (std::size_t i = 0; i < channels; ++i) {
    for (std::size_t j = i + 1; j < channels; ++j) {
      total.centered_products[pair] +=
          part.centered_products[pair] + delta[i] * delta[j] * a * b / n;
      ++pair;
    }
  }
  total.frames += part.frames;
  total.peak = std::max(total.peak, part.peak);
}

std::vector<std::optional<double>> dc_offsets(const SpanStatistics& span) {
  std::vector<std::optional<double>> offsets;
  offsets.reserve(span.mean.size());
  for (const double mean : span.mean) {
    if (span.frames == 0) {
      offsets.emplace_back(std::nullopt);
    } else {
      offsets.emplace_back(round_to_resolution(mean, policy::kRatioResolution));
    }
  }
  return offsets;
}

ChannelPairCorrelations channel_pair_correlations(const SpanStatistics& span) {
  const std::size_t channels = span.mean.size();
  if (channels < 2) {
    return std::nullopt;
  }
  std::vector<std::optional<double>> correlations;
  correlations.reserve(pair_count(channels));
  std::size_t pair = 0;
  for (std::size_t i = 0; i < channels; ++i) {
    for (std::size_t j = i + 1; j < channels; ++j) {
      const bool constant = span.frames == 0 ||
                            span.minimum[i] == span.maximum[i] ||
                            span.minimum[j] == span.maximum[j];
      const double denominator =
          std::sqrt(span.centered_squares[i] * span.centered_squares[j]);
      if (constant || !(denominator > 0.0)) {
        correlations.emplace_back(std::nullopt);
      } else {
        const double r = std::clamp(span.centered_products[pair] / denominator, -1.0, 1.0);
        correlations.emplace_back(round_to_resolution(r, policy::kRatioResolution));
      }
      ++pair;
    }
  }
  return correlations;
}

std::optional<double> peak_dbfs(double linear_peak) {
  if (!(linear_peak > 0.0)) {
    return std::nullopt;
  }
  return round_to_resolution(20.0 * std::log10(linear_peak), policy::kLevelResolutionDb);
}

}  // namespace svp::audio::signal_health
