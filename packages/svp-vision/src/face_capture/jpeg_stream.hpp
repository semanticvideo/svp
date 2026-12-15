#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace svp::vision::face_capture {

// The JPEG files of a stream that holds one after another and nothing else,
// as views into it. Each file's end is found by walking its segments, so
// bytes that only look like an end marker do not split it. Throws
// FaceCaptureError for anything else, a cut-off file included.
[[nodiscard]] std::vector<std::span<const std::uint8_t>> split_jpeg_stream(
    std::span<const std::uint8_t> stream);

}  // namespace svp::vision::face_capture
