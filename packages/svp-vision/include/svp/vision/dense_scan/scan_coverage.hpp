#pragma once

// What a dense scan covered, for the provenance of what it fed: every decoded
// frame of the primary video stream, the raster and pixel format each was
// measured at, and how the scan ended. The scan keeps no picture of any frame
// and writes no frame record: it measures.

#include "svp/vision/dense_scan/dense_frame_scan.hpp"

#include <nlohmann/json.hpp>

namespace svp::vision::dense_scan {

[[nodiscard]] nlohmann::json scan_coverage_to_json(const DenseScanResult& scan);

}  // namespace svp::vision::dense_scan
