#pragma once

// Snapshot files for the face tests, put together segment by segment so a
// test can damage one part of one.

#include <cstdint>
#include <string>
#include <vector>

namespace svp::validation::test {

struct JpegSegment {
  std::uint8_t marker = 0;
  // Without the two length bytes.
  std::string payload;
};

// Positions in picture_segments().
inline constexpr std::size_t kQuantizationSegment = 0;
inline constexpr std::size_t kFrameSegment = 1;
inline constexpr std::size_t kHuffmanSegment = 2;
inline constexpr std::size_t kScanSegment = 3;

// The segments of a baseline 4:2:0 picture of the policy's size.
[[nodiscard]] std::vector<JpegSegment> picture_segments();

// The coded data of a picture that differs for each `number`.
[[nodiscard]] std::string picture_scan(std::uint32_t number);

// Start of image, the segments, the coded data, end of image.
[[nodiscard]] std::string jpeg_of(const std::vector<JpegSegment>& segments,
                                  const std::string& scan);

// A valid snapshot file, different for each `number`.
[[nodiscard]] std::string test_picture(std::uint32_t number);

}  // namespace svp::validation::test
