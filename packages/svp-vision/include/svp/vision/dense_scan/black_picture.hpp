#pragma once

// What a black picture is, for every observation made on the dense scan: the
// black spans of picture health (RC2 §10.8) and the black frames of shot
// detection (§12.2) read this one definition, so a frame one calls black the
// other does too.
//
// FFmpeg blackdetect's defaults: a raster cell is black at or below 10% of the
// luma range (pix_th 0.10; 10% of 255 is 25.5, so codes up to 25) and a
// picture is black when 98% of its cells are (pic_th 0.98). Luma is the scan's
// 8-bit BT.709 code (frame_signals.hpp).

#include "svp/vision/dense_scan/frame_signals.hpp"

#include <cstdint>

namespace svp::vision::dense_scan {

inline constexpr int kBlackLumaCeilingCode = 25;
inline constexpr int kBlackAreaPercent = 98;

// Raster cells of a frame at or below the black luma ceiling.
[[nodiscard]] std::uint32_t black_cells(const FrameSignals& signals);

// Whether a cell of luma `code` is black.
[[nodiscard]] constexpr bool is_black_cell(int code) { return code <= kBlackLumaCeilingCode; }

// Whether a frame with `cells` black raster cells is black.
[[nodiscard]] bool is_black_picture(std::uint32_t cells);

}  // namespace svp::vision::dense_scan
