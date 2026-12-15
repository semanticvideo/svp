#include "jpeg_stream.hpp"

#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <cstddef>

namespace svp::vision::face_capture {
namespace {

// Marker codes of ITU-T T.81 Table B.1, after their 0xFF.
constexpr std::uint8_t kMarkerPrefix = 0xFF;
constexpr std::uint8_t kStuffedByte = 0x00;
constexpr std::uint8_t kFirstRestart = 0xD0;
constexpr std::uint8_t kLastRestart = 0xD7;
constexpr std::uint8_t kStartOfImage = 0xD8;
constexpr std::uint8_t kEndOfImage = 0xD9;
constexpr std::uint8_t kStartOfScan = 0xDA;
constexpr std::size_t kLengthBytes = 2;

class JpegWalker {
 public:
  JpegWalker(std::span<const std::uint8_t> bytes, std::size_t at) : bytes_(bytes), at_(at) {}

  // The position after the file that starts at the walker's position.
  std::size_t file_end() {
    if (next_marker() != kStartOfImage) fail();
    while (true) {
      const std::uint8_t marker = next_marker();
      if (marker == kEndOfImage) return at_;
      if (marker == kStartOfImage || marker == kStuffedByte) fail();
      skip_segment();
      if (marker == kStartOfScan) skip_scan_data();
    }
  }

 private:
  [[noreturn]] static void fail() {
    throw FaceCaptureError("the picture encoder returned something that is not JPEG");
  }

  std::uint8_t take() {
    if (at_ >= bytes_.size()) fail();
    return bytes_[at_++];
  }

  std::uint8_t next_marker() {
    if (take() != kMarkerPrefix) fail();
    std::uint8_t code = take();
    while (code == kMarkerPrefix) code = take();  // Padding before a marker.
    return code;
  }

  // A segment's length counts itself but not its marker.
  void skip_segment() {
    const std::size_t high = take();
    const std::size_t length = (high << 8) | take();
    if (length < kLengthBytes || length - kLengthBytes > bytes_.size() - at_) fail();
    at_ += length - kLengthBytes;
  }

  // Stops at the first marker that is neither a stuffed 0xFF nor a restart.
  void skip_scan_data() {
    while (true) {
      const std::size_t start = at_;
      if (take() != kMarkerPrefix) continue;
      std::uint8_t code = take();
      while (code == kMarkerPrefix) code = take();
      if (code == kStuffedByte || (code >= kFirstRestart && code <= kLastRestart)) continue;
      at_ = start;
      return;
    }
  }

  std::span<const std::uint8_t> bytes_;
  std::size_t at_;
};

}  // namespace

std::vector<std::span<const std::uint8_t>> split_jpeg_stream(
    std::span<const std::uint8_t> stream) {
  std::vector<std::span<const std::uint8_t>> files;
  for (std::size_t start = 0; start < stream.size();) {
    const std::size_t end = JpegWalker(stream, start).file_end();
    files.push_back(stream.subspan(start, end - start));
    start = end;
  }
  return files;
}

}  // namespace svp::vision::face_capture
