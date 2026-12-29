#include "svp/vision/shot_detection/shot_detection_policy.hpp"

#include "svp/vision/dense_scan/black_picture.hpp"

#include <algorithm>
#include <cmath>

namespace svp::vision::shot_detection {

std::size_t frames_at_source_rate(std::size_t reference_frames,
                                  std::optional<std::int64_t> frame_duration_us) {
  constexpr double kMicrosecondsPerSecond = 1'000'000.0;
  if (!frame_duration_us || *frame_duration_us <= 0) return std::max<std::size_t>(reference_frames, 1);
  const double seconds = static_cast<double>(reference_frames) / kReferenceFrameRate;
  const double frames = seconds * kMicrosecondsPerSecond / static_cast<double>(*frame_duration_us);
  return std::max<std::size_t>(static_cast<std::size_t>(std::llround(frames)), 1);
}

SourceFrameCounts source_frame_counts(std::optional<std::int64_t> frame_duration_us) {
  SourceFrameCounts counts;
  counts.adaptive_window = frames_at_source_rate(kAdaptiveWindowReferenceFrames, frame_duration_us);
  counts.max_run = frames_at_source_rate(kMaxRunReferenceFrames, frame_duration_us);
  counts.fade_min = frames_at_source_rate(kFadeMinReferenceFrames, frame_duration_us);
  counts.max_black_transition =
      frames_at_source_rate(kMaxBlackTransitionReferenceFrames, frame_duration_us);
  counts.min_shot = frames_at_source_rate(kMinShotReferenceFrames, frame_duration_us);
  std::size_t longest = 0;
  for (std::size_t i = 0; i < kBlendWindowReferenceFrames.size(); ++i) {
    counts.blend_windows[i] = frames_at_source_rate(kBlendWindowReferenceFrames[i], frame_duration_us);
    longest = std::max(longest, counts.blend_windows[i]);
  }
  counts.longest_fade = longest > 1 ? longest - 1 : 0;
  // A blend window and the windows beside it span 3 * longest + 1 frames; a
  // change run needs the frame before it, itself, and its surroundings after
  // it.
  constexpr std::size_t kBlendWindowSpans = 3;
  counts.kept_frames =
      std::max(kBlendWindowSpans * longest + 1, counts.max_run + counts.adaptive_window + 2);
  return counts;
}

nlohmann::json policy_to_json() {
  return {
      {"version", kPolicyVersion},
      {"families", {"hsv_content_delta", "adaptive_rolling_delta", "rgb_intensity_threshold",
                    "y_histogram_correlation", "minimum_shot_length", "blend_fit"}},
      {"content_scale", kContentScale},
      {"content_cells", "every cell but those black in both frames, unless all are"},
      {"reference_frame_rate", kReferenceFrameRate},
      {"cuts",
       {{"run_min_content", kRunMinContent},
        {"adaptive_ratio", kAdaptiveRatio},
        {"adaptive_window_reference_frames", kAdaptiveWindowReferenceFrames},
        {"cut_content", kCutContent},
        {"cut_histogram_correlation", kCutHistogramCorrelation},
        {"max_run_reference_frames", kMaxRunReferenceFrames}}},
      {"fades",
       {{"black",
         {{"luma_ceiling_code", dense_scan::kBlackLumaCeilingCode},
          {"area_percent", dense_scan::kBlackAreaPercent}}},
        {"fade_min_reference_frames", kFadeMinReferenceFrames},
        {"fade_floor", kFadeFloor},
        {"max_black_transition_reference_frames", kMaxBlackTransitionReferenceFrames}}},
      {"blends",
       {{"window_reference_frames", kBlendWindowReferenceFrames},
        {"min_content", kBlendMinContent},
        {"max_residual", kBlendMaxResidual},
        {"min_middle_share", kBlendMinMiddleShare},
        {"max_middle_share", kBlendMaxMiddleShare},
        {"min_ratio_to_steadier_side", kAdaptiveRatio},
        {"boundary_share", kBlendBoundaryShare}}},
      {"min_shot_reference_frames", kMinShotReferenceFrames},
  };
}

}  // namespace svp::vision::shot_detection
