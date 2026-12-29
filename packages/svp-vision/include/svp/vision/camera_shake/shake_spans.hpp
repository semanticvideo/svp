#pragma once

// Camera shake spans (RC2 §10.9): each camera path (camera_path.hpp) is cut
// into runs of frames whose windowed jitter is at or above the shake limit
// (camera_shake_policy.hpp) and runs whose jitter is below it. Every span
// records the jitter measured inside it; the limit only decides where spans
// begin and end and which of them reach it.

#include "svp/vision/camera_shake/camera_path.hpp"
#include "svp/vision/picture_health/picture_spans.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace svp::vision::camera_shake {

struct ShakeSpan {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  // The scan index of the span's first frame, and its frame count.
  std::size_t first_frame = 0;
  std::size_t frame_count = 0;
  // Every frame's windowed jitter is at or above the limit; else every
  // frame's is below it.
  bool exceeds_limit = false;
  // Share of the frame pairs ending in the span whose motion was measured.
  double measured_share = 0.0;
  // Jitter of the picture centre: root mean square and largest, as
  // fractions of the picture width (x) and height (y), and as visual angle.
  double rms_x = 0.0;
  double rms_y = 0.0;
  double peak_x = 0.0;
  double peak_y = 0.0;
  double rms_arcmin = 0.0;
  double peak_arcmin = 0.0;
  // The smallest and largest windowed jitter of the span's frames.
  double window_rms_arcmin_min = 0.0;
  double window_rms_arcmin_max = 0.0;
  // The strongest frequency of the jitter, and the power-weighted mean
  // frequency; empty when the span has too few frames to have one.
  std::optional<double> dominant_frequency_hz;
  std::optional<double> mean_frequency_hz;
};

// The spans of one path. `intervals` are the scan's frame intervals
// (picture_health::frame_intervals); `angles` the picture's size in arc
// minutes.
[[nodiscard]] std::vector<ShakeSpan> shake_spans(
    const CameraPath& path,
    const std::vector<std::optional<picture_health::FrameInterval>>& intervals,
    PictureAngles angles);

}  // namespace svp::vision::camera_shake
