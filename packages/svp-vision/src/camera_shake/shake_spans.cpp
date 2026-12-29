#include "svp/vision/camera_shake/shake_spans.hpp"

#include "svp/vision/camera_shake/camera_shake_policy.hpp"
#include "svp/vision/camera_shake/jitter_frequency.hpp"

#include <algorithm>
#include <cmath>
#include <span>

namespace svp::vision::camera_shake {
namespace {

// Frames [from, to) of `path`.
ShakeSpan measure_span(const CameraPath& path, std::size_t from, std::size_t to,
                       const std::vector<std::optional<picture_health::FrameInterval>>& intervals,
                       PictureAngles angles) {
  const std::size_t first = path.stretch.first_frame + from;
  const std::size_t last = path.stretch.first_frame + to - 1;
  ShakeSpan span;
  span.start_us = intervals[first]->start_us;
  span.end_us = intervals[last]->end_us;
  span.first_frame = first;
  span.frame_count = to - from;
  span.exceeds_limit = path.window_rms_arcmin[from] >= kShakeLimitArcmin;

  // Pair p joins frames p and p + 1 of the path; the pairs ending in the
  // span are those ending at its frames after the path's first.
  std::size_t pairs = 0;
  std::size_t measured = 0;
  for (std::size_t frame = std::max<std::size_t>(from, 1); frame < to; ++frame) {
    ++pairs;
    if (path.pair_measured[frame - 1]) ++measured;
  }
  span.measured_share =
      pairs == 0 ? (path.pair_measured[0] ? 1.0 : 0.0)
                 : static_cast<double>(measured) / static_cast<double>(pairs);

  double sum_x = 0.0;
  double sum_y = 0.0;
  span.window_rms_arcmin_min = path.window_rms_arcmin[from];
  span.window_rms_arcmin_max = path.window_rms_arcmin[from];
  for (std::size_t i = from; i < to; ++i) {
    const double x = path.jitter_x_arcmin[i];
    const double y = path.jitter_y_arcmin[i];
    sum_x += x * x;
    sum_y += y * y;
    span.peak_x = std::max(span.peak_x, std::abs(x) / angles.width_arcmin);
    span.peak_y = std::max(span.peak_y, std::abs(y) / angles.height_arcmin);
    span.peak_arcmin = std::max(span.peak_arcmin, std::hypot(x, y));
    span.window_rms_arcmin_min = std::min(span.window_rms_arcmin_min, path.window_rms_arcmin[i]);
    span.window_rms_arcmin_max = std::max(span.window_rms_arcmin_max, path.window_rms_arcmin[i]);
  }
  const double frames = static_cast<double>(span.frame_count);
  span.rms_x = std::sqrt(sum_x / frames) / angles.width_arcmin;
  span.rms_y = std::sqrt(sum_y / frames) / angles.height_arcmin;
  span.rms_arcmin = std::sqrt((sum_x + sum_y) / frames);

  const auto range = [from, to](const std::vector<double>& values) {
    return std::span<const double>(values).subspan(from, to - from);
  };
  if (const std::optional<JitterFrequency> frequency = jitter_frequency(
          range(path.jitter_x_arcmin), range(path.jitter_y_arcmin),
          std::span<const std::int64_t>(path.times_us).subspan(from, to - from))) {
    span.dominant_frequency_hz = frequency->dominant_hz;
    span.mean_frequency_hz = frequency->mean_hz;
  }
  return span;
}

}  // namespace

std::vector<ShakeSpan> shake_spans(
    const CameraPath& path,
    const std::vector<std::optional<picture_health::FrameInterval>>& intervals,
    PictureAngles angles) {
  std::vector<ShakeSpan> spans;
  const std::size_t frames = path.window_rms_arcmin.size();
  std::size_t from = 0;
  for (std::size_t i = 1; i <= frames; ++i) {
    const bool ends = i == frames || (path.window_rms_arcmin[i] >= kShakeLimitArcmin) !=
                                         (path.window_rms_arcmin[from] >= kShakeLimitArcmin);
    if (!ends) continue;
    spans.push_back(measure_span(path, from, i, intervals, angles));
    from = i;
  }
  return spans;
}

}  // namespace svp::vision::camera_shake
