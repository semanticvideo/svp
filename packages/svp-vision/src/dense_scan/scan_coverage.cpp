#include "svp/vision/dense_scan/scan_coverage.hpp"

#include "svp/vision/dense_scan/dense_scan_policy.hpp"

#include <cstddef>

namespace svp::vision::dense_scan {

nlohmann::json scan_coverage_to_json(const DenseScanResult& scan) {
  std::size_t timed = 0;
  for (const auto& pts : scan.frame_pts_us) {
    if (pts) ++timed;
  }
  return {{"policy_version", kDenseScanPolicyVersion},
          {"frames", "every_decoded_frame"},
          {"raster_width", kRasterWidth},
          {"raster_height", kRasterHeight},
          {"pixel_format", kPixelFormat},
          {"scale_algorithm", kScaleAlgorithm},
          {"frame_records", false},
          {"status", scan.status == DenseScanStatus::complete ? "complete" : "partial"},
          {"frames_decoded", scan.frames_decoded},
          {"frames_timed", timed},
          {"error", scan.error}};
}

}  // namespace svp::vision::dense_scan
