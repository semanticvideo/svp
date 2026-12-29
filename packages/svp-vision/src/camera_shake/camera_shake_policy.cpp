#include "svp/vision/camera_shake/camera_shake_policy.hpp"

#include <algorithm>

namespace svp::vision::camera_shake {

std::size_t background_span_frames(std::optional<std::int64_t> frame_duration_us) {
  if (!frame_duration_us || *frame_duration_us <= 0) return 0;
  return std::max<std::size_t>(1, static_cast<std::size_t>(kBackgroundSpanUs / *frame_duration_us));
}

nlohmann::json policy_to_json() {
  return {
      {"version", kPolicyVersion},
      {"points",
       {{"grid_cells_wide", kGridCellsWide},
        {"grid_cells_high", kGridCellsHigh},
        {"points_per_cell", kPointsPerCell},
        {"corner_method", "shi_tomasi"},
        {"corner_block_px", kCornerBlockPx},
        {"corner_quality", kCornerQuality},
        {"point_spacing_px", kPointSpacingPx}}},
      {"tracking",
       {{"method", "pyramidal_lucas_kanade"},
        {"window_px", kTrackWindowPx},
        {"pyramid_levels", kTrackPyramidLevels},
        {"iterations", kTrackIterations},
        {"precision_px", kTrackPrecisionPx},
        {"min_eigenvalue", kTrackMinEigenvalue},
        {"round_trip_limit_px", kRoundTripLimitPx}}},
      {"frame_motion",
       {{"model", "similarity"},
        {"fit", "ransac"},
        {"fit_tolerance_px", kFitTolerancePx},
        {"fit_iterations", kFitIterations},
        {"fit_confidence", kFitConfidence},
        {"fit_refine_iterations", kFitRefineIterations},
        {"background_span_us", kBackgroundSpanUs},
        {"agreement_tolerance_px", kAgreementTolerancePx},
        {"agreement_share",
         static_cast<double>(kAgreementNumerator) / static_cast<double>(kAgreementDenominator)},
        {"minimum_tracked_points", kMinimumTrackedPoints}}},
      {"viewing",
       {{"geometry", "WCAG 2.3.1 visual field"},
        {"picture_width_degrees", kPictureWidthDegrees}}},
      {"path",
       {{"smoothing", "tricube_local_regression"},
        {"smoothing_degree", kPathFitDegree},
        {"smoothing_window_us", kSmoothingWindowUs},
        {"rms_window_us", kRmsWindowUs},
        {"minimum_stretch_us", kMinimumStretchUs}}},
      {"shake_limit_arcmin", kShakeLimitArcmin},
      {"deliberate_motion_arcmin_per_second", kDeliberateMotionArcminPerSecond},
      {"minimum_move_us", kMinimumMoveUs},
  };
}

}  // namespace svp::vision::camera_shake
