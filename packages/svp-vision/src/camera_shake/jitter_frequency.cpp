#include "svp/vision/camera_shake/jitter_frequency.hpp"

#include <opencv2/core.hpp>

#include <vector>

namespace svp::vision::camera_shake {
namespace {

constexpr double kMicrosecondsPerSecond = 1'000'000.0;

std::vector<double> centred(std::span<const double> values) {
  double mean = 0.0;
  for (const double value : values) mean += value;
  mean /= static_cast<double>(values.size());
  std::vector<double> out;
  out.reserve(values.size());
  for (const double value : values) out.push_back(value - mean);
  return out;
}

// Power of each frequency bin of `values`, zero-padded to `length`.
std::vector<double> power_spectrum(const std::vector<double>& values, int length) {
  cv::Mat signal = cv::Mat::zeros(1, length, CV_64F);
  for (std::size_t i = 0; i < values.size(); ++i) {
    signal.at<double>(0, static_cast<int>(i)) = values[i];
  }
  cv::Mat spectrum;
  cv::dft(signal, spectrum, cv::DFT_COMPLEX_OUTPUT);
  std::vector<double> power(static_cast<std::size_t>(length / 2 + 1));
  for (std::size_t bin = 0; bin < power.size(); ++bin) {
    const cv::Vec2d value = spectrum.at<cv::Vec2d>(0, static_cast<int>(bin));
    power[bin] = value[0] * value[0] + value[1] * value[1];
  }
  return power;
}

}  // namespace

std::optional<JitterFrequency> jitter_frequency(std::span<const double> jitter_x,
                                                std::span<const double> jitter_y,
                                                std::span<const std::int64_t> times_us) {
  const std::size_t frames = times_us.size();
  if (frames < kMinimumSpectrumFrames || jitter_x.size() != frames ||
      jitter_y.size() != frames || times_us.back() <= times_us.front()) {
    return std::nullopt;
  }
  const double interval_s = static_cast<double>(times_us.back() - times_us.front()) /
                            static_cast<double>(frames - 1) / kMicrosecondsPerSecond;
  const int length = cv::getOptimalDFTSize(static_cast<int>(frames));
  const double bin_hz = 1.0 / (interval_s * static_cast<double>(length));
  const std::vector<double> x = power_spectrum(centred(jitter_x), length);
  const std::vector<double> y = power_spectrum(centred(jitter_y), length);

  double total = 0.0;
  double weighted = 0.0;
  double strongest = 0.0;
  std::size_t strongest_bin = 0;
  for (std::size_t bin = 1; bin < x.size(); ++bin) {
    const double power = x[bin] + y[bin];
    total += power;
    weighted += power * static_cast<double>(bin);
    if (power > strongest) {
      strongest = power;
      strongest_bin = bin;
    }
  }
  if (total <= 0.0) return std::nullopt;
  return JitterFrequency{.dominant_hz = static_cast<double>(strongest_bin) * bin_hz,
                         .mean_hz = weighted / total * bin_hz};
}

}  // namespace svp::vision::camera_shake
