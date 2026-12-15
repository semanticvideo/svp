#pragma once

// Snapshot pictures as the package stores them (RC2 §13.5.2 Snapshots):
// baseline 4:2:0 JPEG without metadata, made by the build's own ffmpeg. The
// bytes of one picture depend only on its own pixels, never on which
// pictures are encoded with it.

#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace svp::vision::face_capture {

// ffmpeg's mjpeg scale, 2 (best) to 31. At 2 the matcher does as well as on
// uncompressed pictures, at about 10 KB each.
inline constexpr int kSnapshotQualityScale = 2;
inline constexpr std::string_view kSnapshotEncoder = "ffmpeg mjpeg";
inline constexpr std::string_view kSnapshotPixelFormat = "yuvj420p";

// One JPEG per picture, in order. Each input is kSnapshotEdgePx x
// kSnapshotEdgePx packed 8-bit RGB. Runs one ffmpeg process, or none for no
// pictures. Throws FaceCaptureError (face_window_outcome.hpp) when ffmpeg
// fails, returns another number of pictures, or a picture exceeds
// kMaxSnapshotBytes.
[[nodiscard]] std::vector<std::vector<std::uint8_t>> encode_face_snapshots(
    const std::filesystem::path& ffmpeg_path,
    std::span<const std::vector<std::uint8_t>> pictures_rgb);

}  // namespace svp::vision::face_capture
