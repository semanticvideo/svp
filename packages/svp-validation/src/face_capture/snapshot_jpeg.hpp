#pragma once

// The form of a snapshot file (RC2 §13.5.2 Snapshots): one baseline JPEG
// image of the policy's size, 8-bit 4:2:0, with no metadata. Only the marker
// structure is read. No pixel is decoded, and nothing is allocated.

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace svp::validation::face_capture {

// What keeps `bytes` from being such a picture, or nullopt. The text names
// no value of the file.
[[nodiscard]] std::optional<std::string_view> snapshot_jpeg_defect(
    std::span<const std::byte> bytes);

}  // namespace svp::validation::face_capture
