#include "svp/vision/picture_health/picture_health_policy.hpp"

namespace svp::vision::picture_health {

nlohmann::json policy_to_json() {
  return {
      {"version", kPolicyVersion},
      {"luma", "bt709_luma_8bit_full_range"},
      {"black",
       {{"luma_ceiling_code", dense_scan::kBlackLumaCeilingCode},
        {"area_percent", dense_scan::kBlackAreaPercent},
        {"minimum_duration_us", kBlackMinimumDurationUs}}},
      {"freeze",
       {{"delta_ceiling", kFreezeDeltaCeiling},
        {"minimum_duration_us", kFreezeMinimumDurationUs}}},
      {"flash",
       {{"standard", "WCAG 2.3.1 general flash threshold"},
        {"luminance", "wcag_relative_luminance"},
        {"luminance_change", kFlashLuminanceChange},
        {"darker_luminance_ceiling", kFlashDarkerLuminanceCeiling},
        {"window_us", kFlashWindowUs},
        {"transitions_allowed", kFlashTransitionsAllowed},
        {"coincidence_us", kFlashCoincidenceUs},
        {"field_cells_wide", kFieldCellsWide},
        {"field_cells_high", kFieldCellsHigh},
        {"field_area_percent", kFlashFieldAreaPercent},
        {"field_cells_counted", kFlashFieldCells},
        {"field_mean_change", kFlashFieldMeanChange}}},
      {"exposure",
       {{"crushed_luma_ceiling_code", kCrushedLumaCeilingCode},
        {"clipped_luma_floor_code", kClippedLumaFloorCode},
        {"field_cells", kFieldCells},
        {"minimum_duration_us", kExposureMinimumDurationUs}}},
  };
}

}  // namespace svp::vision::picture_health
