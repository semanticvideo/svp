#include "svp/vision/camera_shake/camera_path.hpp"

#include "svp/vision/camera_shake/camera_shake_policy.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace svp::vision::camera_shake {
namespace {

// For each frame, how many frames on each side a centred window of
// `window_us` takes: as many as lie within half the window on both sides, so
// the window stays centred near either end of the stretch.
std::vector<std::size_t> half_windows(const std::vector<std::int64_t>& times,
                                      std::int64_t window_us) {
  const std::int64_t half = window_us / 2;
  std::vector<std::size_t> halves(times.size());
  std::size_t left = 0;
  std::size_t right = 0;
  for (std::size_t i = 0; i < times.size(); ++i) {
    while (times[i] - times[left] > half) ++left;
    if (right < i) right = i;
    while (right + 1 < times.size() && times[right + 1] - times[i] <= half) ++right;
    halves[i] = std::min(i - left, right - i);
  }
  return halves;
}

std::vector<double> centred_mean(const std::vector<double>& values,
                                 const std::vector<std::size_t>& halves) {
  std::vector<double> sums(values.size() + 1, 0.0);
  for (std::size_t i = 0; i < values.size(); ++i) sums[i + 1] = sums[i] + values[i];
  std::vector<double> means(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    const std::size_t from = i - halves[i];
    const std::size_t to = i + halves[i] + 1;
    means[i] = (sums[to] - sums[from]) / static_cast<double>(to - from);
  }
  return means;
}

constexpr std::size_t kFitTerms = static_cast<std::size_t>(kPathFitDegree) + 1;

// The constant term of the weighted least-squares polynomial through
// `normal` (the normal equations, kFitTerms rows of kFitTerms + 1), by
// Gaussian elimination with partial pivoting.
double constant_term(std::array<std::array<double, kFitTerms + 1>, kFitTerms>& normal) {
  for (std::size_t column = 0; column < kFitTerms; ++column) {
    std::size_t pivot = column;
    for (std::size_t row = column + 1; row < kFitTerms; ++row) {
      if (std::abs(normal[row][column]) > std::abs(normal[pivot][column])) pivot = row;
    }
    std::swap(normal[column], normal[pivot]);
    for (std::size_t row = column + 1; row < kFitTerms; ++row) {
      const double factor = normal[row][column] / normal[column][column];
      for (std::size_t k = column; k <= kFitTerms; ++k) {
        normal[row][k] -= factor * normal[column][k];
      }
    }
  }
  std::array<double, kFitTerms> terms{};
  for (std::size_t row = kFitTerms; row-- > 0;) {
    double value = normal[row][kFitTerms];
    for (std::size_t k = row + 1; k < kFitTerms; ++k) value -= normal[row][k] * terms[k];
    terms[row] = value / normal[row][row];
  }
  return terms[0];
}

// The local regression of camera_shake_policy.hpp at each frame: the
// tricube-weighted polynomial in time through the frame's centred window,
// taken at the frame. A window too short to fix the polynomial keeps the
// frame's own value.
std::vector<double> local_fit(const std::vector<double>& values,
                              const std::vector<std::int64_t>& times,
                              const std::vector<std::size_t>& halves) {
  const double radius_us = static_cast<double>(kSmoothingWindowUs) / 2.0;
  std::vector<double> fitted(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    if (2 * halves[i] + 1 < kFitTerms) {
      fitted[i] = values[i];
      continue;
    }
    std::array<std::array<double, kFitTerms + 1>, kFitTerms> normal{};
    for (std::size_t j = i - halves[i]; j <= i + halves[i]; ++j) {
      const double offset_us = static_cast<double>(times[j] - times[i]);
      const double reach = std::min(1.0, std::abs(offset_us) / radius_us);
      const double cube = 1.0 - reach * reach * reach;
      const double weight = cube * cube * cube;
      // Offsets in seconds keep the powers near 1.
      const double t = offset_us / 1e6;
      std::array<double, 2 * kFitTerms - 1> powers{};
      powers[0] = weight;
      for (std::size_t k = 1; k < powers.size(); ++k) powers[k] = powers[k - 1] * t;
      for (std::size_t row = 0; row < kFitTerms; ++row) {
        for (std::size_t column = 0; column < kFitTerms; ++column) {
          normal[row][column] += powers[row + column];
        }
        normal[row][kFitTerms] += powers[row] * values[j];
      }
    }
    fitted[i] = constant_term(normal);
  }
  return fitted;
}

// The motion of each frame pair of the stretch; an unmeasured pair takes the
// straight line between the nearest measured pairs on either side, or the
// nearest one at an end.
std::vector<FrameMotion> filled_motions(std::span<const FrameMotion> motions, Stretch stretch,
                                        std::vector<bool>& measured) {
  const std::size_t pairs = stretch.last_frame - stretch.first_frame;
  std::vector<FrameMotion> filled(pairs);
  std::vector<std::size_t> known;
  measured.assign(pairs, false);
  for (std::size_t p = 0; p < pairs; ++p) {
    filled[p] = motions[stretch.first_frame + 1 + p];
    if (filled[p].measured) {
      measured[p] = true;
      known.push_back(p);
    }
  }
  if (known.empty()) return {};
  std::size_t next = 0;
  for (std::size_t p = 0; p < pairs; ++p) {
    if (measured[p]) {
      ++next;
      continue;
    }
    if (next == 0) {
      filled[p] = filled[known.front()];
    } else if (next == known.size()) {
      filled[p] = filled[known.back()];
    } else {
      const std::size_t before = known[next - 1];
      const std::size_t after = known[next];
      const double t = static_cast<double>(p - before) / static_cast<double>(after - before);
      const auto between = [t](double a, double b) { return a + (b - a) * t; };
      filled[p].shift_x = between(filled[before].shift_x, filled[after].shift_x);
      filled[p].shift_y = between(filled[before].shift_y, filled[after].shift_y);
      filled[p].log_scale = between(filled[before].log_scale, filled[after].log_scale);
      filled[p].rotation = between(filled[before].rotation, filled[after].rotation);
    }
    filled[p].measured = false;
  }
  return filled;
}

}  // namespace

PictureAngles picture_angles(double display_aspect_ratio) {
  const double width = kPictureWidthDegrees * kArcminPerDegree;
  return {.width_arcmin = width, .height_arcmin = width / display_aspect_ratio};
}

std::optional<CameraPath> camera_path(std::span<const FrameMotion> motions,
                                      std::span<const std::optional<std::int64_t>> frame_pts_us,
                                      Stretch stretch, PictureAngles angles) {
  if (stretch.last_frame <= stretch.first_frame) return std::nullopt;
  CameraPath path;
  path.stretch = stretch;
  for (std::size_t f = stretch.first_frame; f <= stretch.last_frame; ++f) {
    path.times_us.push_back(*frame_pts_us[f]);
  }
  if (path.times_us.back() - path.times_us.front() < kMinimumStretchUs) return std::nullopt;
  const std::vector<FrameMotion> filled = filled_motions(motions, stretch, path.pair_measured);
  if (filled.empty()) return std::nullopt;

  const std::size_t frames = path.times_us.size();
  path.x.assign(frames, 0.0);
  path.y.assign(frames, 0.0);
  path.log_scale.assign(frames, 0.0);
  path.rotation.assign(frames, 0.0);
  for (std::size_t i = 1; i < frames; ++i) {
    path.x[i] = path.x[i - 1] + filled[i - 1].shift_x;
    path.y[i] = path.y[i - 1] + filled[i - 1].shift_y;
    path.log_scale[i] = path.log_scale[i - 1] + filled[i - 1].log_scale;
    path.rotation[i] = path.rotation[i - 1] + filled[i - 1].rotation;
  }
  const std::vector<std::size_t> fit_halves = half_windows(path.times_us, kSmoothingWindowUs);
  path.smooth_x = local_fit(path.x, path.times_us, fit_halves);
  path.smooth_y = local_fit(path.y, path.times_us, fit_halves);
  path.smooth_log_scale = local_fit(path.log_scale, path.times_us, fit_halves);
  path.smooth_rotation = local_fit(path.rotation, path.times_us, fit_halves);

  std::vector<double> squared(frames);
  path.jitter_x_arcmin.resize(frames);
  path.jitter_y_arcmin.resize(frames);
  for (std::size_t i = 0; i < frames; ++i) {
    path.jitter_x_arcmin[i] = (path.x[i] - path.smooth_x[i]) * angles.width_arcmin;
    path.jitter_y_arcmin[i] = (path.y[i] - path.smooth_y[i]) * angles.height_arcmin;
    squared[i] = path.jitter_x_arcmin[i] * path.jitter_x_arcmin[i] +
                 path.jitter_y_arcmin[i] * path.jitter_y_arcmin[i];
  }
  path.window_rms_arcmin = centred_mean(squared, half_windows(path.times_us, kRmsWindowUs));
  for (double& value : path.window_rms_arcmin) value = std::sqrt(value);
  return path;
}

}  // namespace svp::vision::camera_shake
