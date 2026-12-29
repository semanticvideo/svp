#include "svp/vision/camera_shake/camera_path.hpp"

#include "svp/vision/camera_shake/camera_shake_policy.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace svp::vision::camera_shake {
namespace {

// Frames [from, to) of a window.
struct Window {
  std::size_t from = 0;
  std::size_t to = 0;
};

// For each frame, the frames of its window of `window_us`: centred on the
// frame, or shifted to lie inside the stretch near either end, so a frame
// near an end is judged on as much of the path as one in the middle; the
// whole stretch when it is shorter than the window.
std::vector<Window> windows(const std::vector<std::int64_t>& times, std::int64_t window_us) {
  const std::int64_t first = times.front();
  const std::int64_t last = times.back();
  std::vector<Window> out(times.size());
  for (std::size_t i = 0; i < times.size(); ++i) {
    std::int64_t low = first;
    std::int64_t high = last;
    if (last - first > window_us) {
      low = std::clamp(times[i] - window_us / 2, first, last - window_us);
      high = low + window_us;
    }
    out[i].from = static_cast<std::size_t>(
        std::lower_bound(times.begin(), times.end(), low) - times.begin());
    out[i].to = static_cast<std::size_t>(
        std::upper_bound(times.begin(), times.end(), high) - times.begin());
  }
  return out;
}

std::vector<double> window_means(const std::vector<double>& values,
                                 const std::vector<Window>& frames) {
  std::vector<double> sums(values.size() + 1, 0.0);
  for (std::size_t i = 0; i < values.size(); ++i) sums[i + 1] = sums[i] + values[i];
  std::vector<double> means(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    means[i] = (sums[frames[i].to] - sums[frames[i].from]) /
               static_cast<double>(frames[i].to - frames[i].from);
  }
  return means;
}

constexpr std::size_t kFitTerms = static_cast<std::size_t>(kPathFitDegree) + 1;

// The constant term of the weighted least-squares polynomial of `terms`
// terms (up to kFitTerms) through `normal`, the normal equations of the full
// degree: their leading `terms` rows and columns are those of the lower
// degree, and column kFitTerms holds the right-hand side. Solved by Gaussian
// elimination with partial pivoting.
double constant_term(std::array<std::array<double, kFitTerms + 1>, kFitTerms> normal,
                     std::size_t terms) {
  for (std::size_t column = 0; column < terms; ++column) {
    std::size_t pivot = column;
    for (std::size_t row = column + 1; row < terms; ++row) {
      if (std::abs(normal[row][column]) > std::abs(normal[pivot][column])) pivot = row;
    }
    std::swap(normal[column], normal[pivot]);
    for (std::size_t row = column + 1; row < terms; ++row) {
      const double factor = normal[row][column] / normal[column][column];
      for (std::size_t k = column; k < terms; ++k) normal[row][k] -= factor * normal[column][k];
      normal[row][kFitTerms] -= factor * normal[column][kFitTerms];
    }
  }
  std::array<double, kFitTerms> solved{};
  for (std::size_t row = terms; row-- > 0;) {
    double value = normal[row][kFitTerms];
    for (std::size_t k = row + 1; k < terms; ++k) value -= normal[row][k] * solved[k];
    solved[row] = value / normal[row][row];
  }
  return solved[0];
}

// The terms of the fit through `weighted` frames of weight above 0: the
// quadratic while it leaves the path a frame to differ from it by, so an
// end frame is not fitted exactly and read as steady; with fewer frames, a
// straight line, which follows a steady move as the quadratic does; and a
// single frame's own value.
constexpr std::size_t kLineTerms = 2;
std::size_t fit_terms(std::size_t weighted) {
  if (weighted > kFitTerms) return kFitTerms;
  return std::min(weighted, kLineTerms);
}

// The local regression of camera_shake_policy.hpp at each frame: the
// tricube-weighted polynomial in time through the frame's window, taken at
// the frame. The kernel reaches half the window, or the farthest frame of a
// window shifted to one side.
std::vector<double> local_fit(const std::vector<double>& values,
                              const std::vector<std::int64_t>& times,
                              const std::vector<Window>& frames) {
  std::vector<double> fitted(values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    const Window window = frames[i];
    double radius_us = static_cast<double>(kSmoothingWindowUs) / 2.0;
    for (const std::size_t j : {window.from, window.to - 1}) {
      radius_us = std::max(radius_us, std::abs(static_cast<double>(times[j] - times[i])));
    }
    std::array<std::array<double, kFitTerms + 1>, kFitTerms> normal{};
    std::size_t weighted = 0;
    for (std::size_t j = window.from; j < window.to; ++j) {
      const double offset_us = static_cast<double>(times[j] - times[i]);
      const double reach = std::min(1.0, std::abs(offset_us) / radius_us);
      const double cube = 1.0 - reach * reach * reach;
      const double weight = cube * cube * cube;
      if (weight <= 0.0) continue;
      ++weighted;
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
    fitted[i] = constant_term(normal, fit_terms(weighted));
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
  const std::vector<Window> fit_windows = windows(path.times_us, kSmoothingWindowUs);
  path.smooth_x = local_fit(path.x, path.times_us, fit_windows);
  path.smooth_y = local_fit(path.y, path.times_us, fit_windows);
  path.smooth_log_scale = local_fit(path.log_scale, path.times_us, fit_windows);
  path.smooth_rotation = local_fit(path.rotation, path.times_us, fit_windows);

  std::vector<double> squared(frames);
  path.jitter_x_arcmin.resize(frames);
  path.jitter_y_arcmin.resize(frames);
  for (std::size_t i = 0; i < frames; ++i) {
    path.jitter_x_arcmin[i] = (path.x[i] - path.smooth_x[i]) * angles.width_arcmin;
    path.jitter_y_arcmin[i] = (path.y[i] - path.smooth_y[i]) * angles.height_arcmin;
    squared[i] = path.jitter_x_arcmin[i] * path.jitter_x_arcmin[i] +
                 path.jitter_y_arcmin[i] * path.jitter_y_arcmin[i];
  }
  path.window_rms_arcmin = window_means(squared, windows(path.times_us, kRmsWindowUs));
  for (double& value : path.window_rms_arcmin) value = std::sqrt(value);
  return path;
}

}  // namespace svp::vision::camera_shake
