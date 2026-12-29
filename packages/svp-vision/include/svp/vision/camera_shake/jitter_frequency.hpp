#pragma once

// The frequency content of a run of camera jitter (camera_path.hpp): its
// discrete Fourier spectrum, with both axes' power added, after the run's
// mean is taken out. The frames are taken as evenly spaced at the run's mean
// frame interval, and the run is padded with zeros to a length the fast
// transform handles quickly, which samples the same spectrum more finely.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace svp::vision::camera_shake {

struct JitterFrequency {
  // The frequency with the most power.
  double dominant_hz = 0.0;
  // The power-weighted mean frequency.
  double mean_hz = 0.0;
};

// Empty when the run has fewer than kMinimumSpectrumFrames frames, did not
// move at all, or its first and last times are not apart.
[[nodiscard]] std::optional<JitterFrequency> jitter_frequency(
    std::span<const double> jitter_x, std::span<const double> jitter_y,
    std::span<const std::int64_t> times_us);

// A spectrum needs at least two frequencies above zero.
inline constexpr std::size_t kMinimumSpectrumFrames = 4;

}  // namespace svp::vision::camera_shake
