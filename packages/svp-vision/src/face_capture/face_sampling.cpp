#include "svp/vision/face_capture/face_sampling.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>
#include <stdexcept>

namespace svp::vision::face_capture {

std::size_t face_sample_stride(std::int64_t tracker_sample_interval_us) {
  if (tracker_sample_interval_us <= 0) {
    throw std::invalid_argument("face sampling needs a positive tracker sample interval");
  }
  return static_cast<std::size_t>(
      std::max<std::int64_t>(1, kMaxSampleIntervalUs / tracker_sample_interval_us));
}

FaceSamplingPlan make_face_sampling_plan(std::int64_t duration_us,
                                         const VisualEntitySamplingOptions& tracker_sampling) {
  FaceSamplingPlan plan;
  plan.duration_us = duration_us;
  plan.tracker_sampling = tracker_sampling;
  plan.windows = make_visual_entity_sampling_plan(duration_us, tracker_sampling);
  plan.stride = face_sample_stride(tracker_sampling.sample_interval_us);
  plan.sample_interval_us =
      static_cast<std::int64_t>(plan.stride) * tracker_sampling.sample_interval_us;
  for (std::size_t window = 0; window < plan.windows.size(); ++window) {
    const auto& timestamps = plan.windows[window].timestamps_us;
    for (std::size_t ordinal = 0; ordinal < timestamps.size(); ordinal += plan.stride) {
      // The next window samples its own start and everything after it.
      if (window + 1 < plan.windows.size() &&
          timestamps[ordinal] >= plan.windows[window + 1].start_us) {
        break;
      }
      plan.samples.push_back({.timestamp_us = timestamps[ordinal],
                              .window_index = window,
                              .output_ordinal = ordinal});
    }
  }
  return plan;
}

std::vector<FaceSample> face_samples_of_window(const FaceSamplingPlan& plan,
                                               std::size_t window_index) {
  std::vector<FaceSample> samples;
  std::copy_if(plan.samples.begin(), plan.samples.end(), std::back_inserter(samples),
               [&](const FaceSample& sample) { return sample.window_index == window_index; });
  return samples;
}

std::optional<std::size_t> find_face_sample(const FaceSamplingPlan& plan,
                                            std::int64_t timestamp_us) {
  const auto found = std::lower_bound(
      plan.samples.begin(), plan.samples.end(), timestamp_us,
      [](const FaceSample& sample, std::int64_t time) { return sample.timestamp_us < time; });
  if (found == plan.samples.end() || found->timestamp_us != timestamp_us) return std::nullopt;
  return static_cast<std::size_t>(found - plan.samples.begin());
}

}  // namespace svp::vision::face_capture
