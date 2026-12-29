#pragma once

// The raster and pixel format of the dense scan (dense_frame_scan.hpp): every
// decoded frame of the primary video stream, made small enough that reading
// all of them costs a fraction of one full-resolution decode pass.
//
// The scan raster measures whole-picture statistics: brightness, its spread,
// colour, and frame-to-frame change. It is not a picture of the frame. A
// detail smaller than one raster cell (1/64 of the width by 1/36 of the
// height) is averaged into its cell and cannot be measured from the scan.
//
// Every value here is recorded in the provenance of what the scan feeds, so a
// reader knows which raster a measurement was made on. Changing one changes
// every measurement made from the scan: bump kDenseScanPolicyVersion with it.

#include <cstddef>
#include <string_view>

namespace svp::vision::dense_scan {

// Names this raster, format and scaler together in provenance.
inline constexpr std::string_view kDenseScanPolicyVersion = "svp-dense-scan-v1";

// 64x36 is 16:9, the shape of most sources, with 2304 cells. It keeps a cell
// small enough that a quarter of a 10-degree visual field (the WCAG 2.3.1 flash
// area, picture_health_policy.hpp) spans dozens of cells, while one frame is
// 6912 bytes, so the scan of a 4K source is bound by decoding, not by
// measuring. A source of another shape is stretched to it: every statistic the
// scan feeds is an area fraction or an area mean, which stretching does not
// change.
inline constexpr int kRasterWidth = 64;
inline constexpr int kRasterHeight = 36;

// Gamma-encoded 8-bit RGB, full range: FFmpeg converts any source pixel format
// and range to it with the colour matrix the source declares, so every source
// is measured on the same scale. Luma and relative luminance are computed from
// it (frame_signals.hpp, flash_transitions.hpp).
inline constexpr std::string_view kPixelFormat = "rgb24";
inline constexpr std::size_t kBytesPerPixel = 3;

// Area averaging: each cell is the mean of the source pixels it covers, so a
// cell's value is the brightness of that part of the picture rather than of one
// sampled pixel, and small noise averages out.
inline constexpr std::string_view kScaleAlgorithm = "area";

// Bytes of one scanned frame.
inline constexpr std::size_t kFrameBytes =
    static_cast<std::size_t>(kRasterWidth) * static_cast<std::size_t>(kRasterHeight) *
    kBytesPerPixel;
inline constexpr std::size_t kRasterCells =
    static_cast<std::size_t>(kRasterWidth) * static_cast<std::size_t>(kRasterHeight);

}  // namespace svp::vision::dense_scan
