#include "face_capture/snapshot_jpeg.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <algorithm>
#include <array>
#include <cstdint>

namespace svp::validation::face_capture {
namespace {

// Marker codes of ITU-T T.81 Table B.1, the byte after 0xFF.
constexpr std::uint8_t kMarkerPrefix = 0xFF;
constexpr std::uint8_t kStuffedByte = 0x00;
constexpr std::uint8_t kBaselineFrame = 0xC0;
constexpr std::uint8_t kHuffmanTables = 0xC4;
constexpr std::uint8_t kFirstRestart = 0xD0;
constexpr std::uint8_t kLastRestart = 0xD7;
constexpr std::uint8_t kStartOfImage = 0xD8;
constexpr std::uint8_t kEndOfImage = 0xD9;
constexpr std::uint8_t kStartOfScan = 0xDA;
constexpr std::uint8_t kQuantizationTables = 0xDB;
constexpr std::uint8_t kRestartInterval = 0xDD;
constexpr std::uint8_t kApplicationZero = 0xE0;
constexpr std::uint8_t kLastApplication = 0xEF;
constexpr std::uint8_t kComment = 0xFE;
constexpr std::uint8_t kFirstFrameType = 0xC0;
constexpr std::uint8_t kLastFrameType = 0xCF;

// T.81 B.2: a segment's length counts its own two bytes.
constexpr std::size_t kLengthBytes = 2;
constexpr std::size_t kComponents = 3;
constexpr std::uint8_t kSampleBits = 8;
// 4:2:0: luma has two samples in each direction for one of each chroma.
constexpr std::array<std::uint8_t, kComponents> kSamplingFactors{0x22, 0x11, 0x11};
constexpr std::size_t kFrameHeaderBytes = 6 + 3 * kComponents;
constexpr std::size_t kScanHeaderBytes = 1 + 2 * kComponents + 3;
// A baseline scan holds every coefficient at full precision.
constexpr std::array<std::uint8_t, 3> kBaselineScanRange{0, 63, 0};
// One table: its class and number, then 64 one-byte values.
constexpr std::size_t kQuantizationTableBytes = 65;
// A Huffman table: its class and number, 16 code counts, then the values.
constexpr std::size_t kHuffmanCountBytes = 16;

constexpr std::array<std::uint8_t, 5> kJfifIdentifier{'J', 'F', 'I', 'F', 0};
// A JFIF header without a thumbnail: the identifier, version, units, two
// densities, and a thumbnail size of 0 x 0.
constexpr std::size_t kPlainJfifBytes = 14;
constexpr std::size_t kThumbnailSizeOffset = 12;

using Bytes = std::span<const std::byte>;
using Defect = std::optional<std::string_view>;

std::uint8_t at(Bytes bytes, std::size_t offset) {
  return std::to_integer<std::uint8_t>(bytes[offset]);
}

std::size_t two_bytes(Bytes bytes, std::size_t offset) {
  return (static_cast<std::size_t>(at(bytes, offset)) << 8U) | at(bytes, offset + 1);
}

// JFIF's own header says how the samples are laid out and carries no
// metadata the spec forbids, unless it has a thumbnail. Every other
// application segment is a home of EXIF, XMP, ICC or a thumbnail.
Defect application_defect(std::uint8_t marker, Bytes payload) {
  const bool jfif = marker == kApplicationZero && payload.size() >= kJfifIdentifier.size() &&
                    std::equal(kJfifIdentifier.begin(), kJfifIdentifier.end(), payload.begin(),
                               [](std::uint8_t expected, std::byte actual) {
                                 return expected == std::to_integer<std::uint8_t>(actual);
                               });
  if (!jfif) return "has a metadata segment";
  if (payload.size() != kPlainJfifBytes || two_bytes(payload, kThumbnailSizeOffset) != 0) {
    return "has a thumbnail";
  }
  return std::nullopt;
}

Defect frame_defect(Bytes payload) {
  if (payload.size() != kFrameHeaderBytes || at(payload, 0) != kSampleBits ||
      at(payload, 5) != kComponents) {
    return "is not an 8-bit picture of three components";
  }
  constexpr auto kEdge = static_cast<std::size_t>(svp::vision::face_capture::kSnapshotEdgePx);
  if (two_bytes(payload, 1) != kEdge || two_bytes(payload, 3) != kEdge) {
    return "is not of the policy's size";
  }
  for (std::size_t component = 0; component < kComponents; ++component) {
    if (at(payload, 6 + 3 * component + 1) != kSamplingFactors[component]) {
      return "is not 4:2:0";
    }
  }
  return std::nullopt;
}

bool whole_quantization_tables(Bytes payload) {
  if (payload.empty() || payload.size() % kQuantizationTableBytes != 0) return false;
  for (std::size_t table = 0; table < payload.size(); table += kQuantizationTableBytes) {
    // The high half is the precision: a baseline picture has one-byte values.
    if ((at(payload, table) >> 4U) != 0) return false;
  }
  return true;
}

bool whole_huffman_tables(Bytes payload) {
  if (payload.empty()) return false;
  while (!payload.empty()) {
    if (payload.size() < 1 + kHuffmanCountBytes) return false;
    std::size_t values = 0;
    for (std::size_t length = 1; length <= kHuffmanCountBytes; ++length) {
      values += at(payload, length);
    }
    if (payload.size() - 1 - kHuffmanCountBytes < values) return false;
    payload = payload.subspan(1 + kHuffmanCountBytes + values);
  }
  return true;
}

// One scan of all three components, in the frame's order.
bool whole_baseline_scan(Bytes payload, Bytes frame) {
  if (payload.size() != kScanHeaderBytes || at(payload, 0) != kComponents) return false;
  for (std::size_t component = 0; component < kComponents; ++component) {
    if (at(payload, 1 + 2 * component) != at(frame, 6 + 3 * component)) return false;
  }
  for (std::size_t index = 0; index < kBaselineScanRange.size(); ++index) {
    if (at(payload, 1 + 2 * kComponents + index) != kBaselineScanRange[index]) return false;
  }
  return true;
}

// The offset of the marker that ends the scan data at `offset`: past stuffed
// bytes and restart markers. The size of `bytes` when there is none.
std::size_t end_of_scan(Bytes bytes, std::size_t offset) {
  for (; offset + 1 < bytes.size(); ++offset) {
    if (at(bytes, offset) != kMarkerPrefix) continue;
    const std::uint8_t next = at(bytes, offset + 1);
    if (next != kStuffedByte && next != kMarkerPrefix &&
        !(next >= kFirstRestart && next <= kLastRestart)) {
      return offset;
    }
  }
  return bytes.size();
}

}  // namespace

Defect snapshot_jpeg_defect(Bytes bytes) {
  constexpr std::string_view kTruncated = "is cut short";
  constexpr std::string_view kNotPlain = "is not a plain baseline JPEG";
  if (bytes.size() < 2 || at(bytes, 0) != kMarkerPrefix || at(bytes, 1) != kStartOfImage) {
    return "is not a JPEG";
  }
  Bytes frame;
  bool quantized = false;
  bool coded = false;
  bool first_segment = true;
  std::size_t offset = 2;
  while (true) {
    if (bytes.size() - offset < 2 + kLengthBytes) return kTruncated;
    if (at(bytes, offset) != kMarkerPrefix) return kNotPlain;
    const std::uint8_t marker = at(bytes, offset + 1);
    const std::size_t length = two_bytes(bytes, offset + 2);
    if (marker == kComment) return "has a metadata segment";
    if (length < kLengthBytes) return kNotPlain;
    if (bytes.size() - offset - 2 < length) return kTruncated;
    const Bytes payload = bytes.subspan(offset + 2 + kLengthBytes, length - kLengthBytes);
    offset += 2 + length;

    if (marker >= kApplicationZero && marker <= kLastApplication) {
      if (const Defect defect = application_defect(marker, payload)) return defect;
      // JFIF puts its one header directly after the start of the image.
      if (!first_segment) return kNotPlain;
    } else if (marker == kQuantizationTables) {
      if (!whole_quantization_tables(payload)) return kNotPlain;
      quantized = true;
    } else if (marker == kHuffmanTables) {
      if (!whole_huffman_tables(payload)) return kNotPlain;
      coded = true;
    } else if (marker == kRestartInterval) {
      if (payload.size() != 2) return kNotPlain;
    } else if (marker == kBaselineFrame) {
      if (!frame.empty()) return "has more than one image";
      if (const Defect defect = frame_defect(payload)) return defect;
      frame = payload;
    } else if (marker >= kFirstFrameType && marker <= kLastFrameType) {
      return "is not a baseline JPEG";
    } else if (marker == kStartOfScan) {
      if (frame.empty() || !quantized || !coded || !whole_baseline_scan(payload, frame)) {
        return kNotPlain;
      }
      break;
    } else {
      return kNotPlain;
    }
    first_segment = false;
  }

  const std::size_t end = end_of_scan(bytes, offset);
  if (end == bytes.size()) return kTruncated;
  if (end == offset || at(bytes, end + 1) != kEndOfImage) return kNotPlain;
  if (end + 2 != bytes.size()) return "has bytes after the image";
  return std::nullopt;
}

}  // namespace svp::validation::face_capture
