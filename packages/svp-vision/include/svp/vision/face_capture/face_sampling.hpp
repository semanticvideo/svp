#pragma once

// Which of the visual tracker's window samples face capture examines (RC2
// §13.5.2 Sampling). It is a function of the video duration and the window
// sampling alone, so the validator replays it from the package.

#include "svp/vision/visual_entity_sampling.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace svp::vision::face_capture {

// One planned face sample: output `output_ordinal` of window `window_index`,
// whose timestamp is `timestamp_us`.
struct FaceSample {
  std::int64_t timestamp_us = 0;
  std::size_t window_index = 0;
  std::size_t output_ordinal = 0;

  bool operator==(const FaceSample&) const = default;
};

struct FaceSamplingPlan {
  std::int64_t duration_us = 0;
  VisualEntitySamplingOptions tracker_sampling;
  // The tracker windows the samples come from, as
  // make_visual_entity_sampling_plan returns them.
  std::vector<VisualEntitySamplingWindow> windows;
  // Every stride-th output of a window, counted from its first.
  std::size_t stride = 1;
  // stride times the tracker's sample interval.
  std::int64_t sample_interval_us = 0;
  // In time order. Two samples are neighbors when one follows the other here.
  std::vector<FaceSample> samples;
};

// The largest number of tracker intervals that fits in
// kMaxSampleIntervalUs, at least 1. Throws std::invalid_argument for a
// non-positive interval.
[[nodiscard]] std::size_t face_sample_stride(std::int64_t tracker_sample_interval_us);

// Throws std::invalid_argument for sampling options that
// make_visual_entity_sampling_plan rejects.
[[nodiscard]] FaceSamplingPlan make_face_sampling_plan(
    std::int64_t duration_us, const VisualEntitySamplingOptions& tracker_sampling);

// The samples of one window, in time order.
[[nodiscard]] std::vector<FaceSample> face_samples_of_window(const FaceSamplingPlan& plan,
                                                             std::size_t window_index);

// The position in plan.samples of the sample at `timestamp_us`.
[[nodiscard]] std::optional<std::size_t> find_face_sample(const FaceSamplingPlan& plan,
                                                          std::int64_t timestamp_us);

}  // namespace svp::vision::face_capture
