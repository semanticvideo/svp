#include "face_test_picture.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

namespace svp::validation::test {
namespace {

// ITU-T T.81 Table B.1 and B.2.
constexpr std::uint8_t kQuantizationTables = 0xDB;
constexpr std::uint8_t kBaselineFrame = 0xC0;
constexpr std::uint8_t kHuffmanTables = 0xC4;
constexpr std::uint8_t kStartOfScan = 0xDA;
constexpr std::size_t kTableValues = 64;
constexpr std::size_t kHuffmanLengths = 16;

std::string bytes_of(std::initializer_list<int> values) {
  std::string bytes;
  for (const int value : values) bytes += static_cast<char>(value);
  return bytes;
}

std::string two_bytes(std::size_t value) {
  return {static_cast<char>(value >> 8U), static_cast<char>(value & 0xFFU)};
}

}  // namespace

std::vector<JpegSegment> picture_segments() {
  const std::string edge =
      two_bytes(static_cast<std::size_t>(svp::vision::face_capture::kSnapshotEdgePx));
  // One table of ones, and one code of length one with the value zero.
  const std::string huffman =
      bytes_of({0, 1}) + std::string(kHuffmanLengths - 1, '\0') + bytes_of({0});
  return {{kQuantizationTables, bytes_of({0}) + std::string(kTableValues, '\x01')},
          {kBaselineFrame, bytes_of({8}) + edge + edge +
                               bytes_of({3, 1, 0x22, 0, 2, 0x11, 0, 3, 0x11, 0})},
          {kHuffmanTables, huffman},
          {kStartOfScan, bytes_of({3, 1, 0, 2, 0, 3, 0, 0, 63, 0})}};
}

std::string picture_scan(std::uint32_t number) {
  // A stuffed 0xFF and a restart marker are coded data, not markers.
  std::string scan = bytes_of({0x55, 0xFF, 0x00, 0xFF, 0xD0, 0x2A});
  for (; number > 0; number /= 10) scan += static_cast<char>('0' + number % 10);
  return scan;
}

std::string jpeg_of(const std::vector<JpegSegment>& segments, const std::string& scan) {
  std::string jpeg = bytes_of({0xFF, 0xD8});
  for (const JpegSegment& segment : segments) {
    jpeg += bytes_of({0xFF, segment.marker}) + two_bytes(segment.payload.size() + 2) +
            segment.payload;
  }
  return jpeg + scan + bytes_of({0xFF, 0xD9});
}

std::string test_picture(std::uint32_t number) {
  return jpeg_of(picture_segments(), picture_scan(number));
}

}  // namespace svp::validation::test
