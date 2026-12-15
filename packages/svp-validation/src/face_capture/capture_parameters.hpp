#pragma once

// The sampling plan and frame sizes the face capture processor record holds
// (RC2 §18.4 rule 4), rebuilt from it and compared with the timeline.

#include "face_capture/face_check.hpp"
#include "svp/vision/face_capture/face_capture_parameters.hpp"

#include <cstdint>
#include <optional>

namespace svp::validation::face_capture {

// The most tracker samples a recorded plan may have before the validator
// refuses to rebuild it. The plan is built in memory from a duration the
// package states, so the duration must be bounded first. This many samples
// are 11 days of video at the densest tracking quality, and take at most a
// few hundred megabytes.
inline constexpr std::int64_t kMaxReplayedTrackerSamples = 5'000'000;

// The parameters of `processor`, or nullopt, with the reason reported, when
// the plan cannot be rebuilt from them. Sizes or a duration that contradict
// the timeline are reported too.
[[nodiscard]] std::optional<svp::vision::face_capture::FaceCaptureParameters>
read_capture_parameters(const FaceCheck& check, const JsonLineRecord& processor);

}  // namespace svp::validation::face_capture
