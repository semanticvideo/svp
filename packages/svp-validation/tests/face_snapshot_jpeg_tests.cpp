// The form a face snapshot file must have (RC2 §13.5.2 Snapshots), read from
// its markers alone.

#include "face_capture/snapshot_jpeg.hpp"
#include "face_test_picture.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using svp::validation::face_capture::snapshot_jpeg_defect;
using svp::validation::test::jpeg_of;
using svp::validation::test::JpegSegment;
using svp::validation::test::kFrameSegment;
using svp::validation::test::kHuffmanSegment;
using svp::validation::test::kQuantizationSegment;
using svp::validation::test::kScanSegment;
using svp::validation::test::picture_scan;
using svp::validation::test::picture_segments;
using svp::validation::test::test_picture;

constexpr std::uint8_t kApplicationZero = 0xE0;
constexpr std::uint8_t kApplicationOne = 0xE1;
constexpr std::uint8_t kApplicationTwo = 0xE2;
constexpr std::uint8_t kComment = 0xFE;
constexpr std::uint8_t kProgressiveFrame = 0xC2;
constexpr std::uint8_t kArithmeticFrame = 0xC9;
constexpr std::uint8_t kArithmeticTables = 0xCC;
constexpr std::uint8_t kLineCount = 0xDC;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error("requirement failed: " + what);
}

bool accepted(const std::string& jpeg) {
  return !snapshot_jpeg_defect(std::as_bytes(std::span(jpeg))).has_value();
}

// A JFIF header whose thumbnail is `width` x 1 pixels.
std::string jfif(char width) {
  using namespace std::string_literals;
  return "JFIF\0\x01\x02\x01\0\x48\0\x48"s + width + (width == 0 ? "\0"s : "\x01"s) +
         std::string(3U * static_cast<std::size_t>(width), 'x');
}

void test_accepted_forms() {
  require(accepted(test_picture(1)), "a baseline picture without metadata");

  auto with_header = picture_segments();
  with_header.insert(with_header.begin(), {kApplicationZero, jfif(0)});
  require(accepted(jpeg_of(with_header, picture_scan(1))),
          "a JFIF header without a thumbnail is no metadata");
}

struct Damage {
  std::string_view what;
  std::function<void(std::vector<JpegSegment>&)> edit;
};

void test_rejected_segments() {
  const auto insert = [](std::size_t position, std::uint8_t marker, std::string payload) {
    return [=](std::vector<JpegSegment>& segments) {
      segments.insert(segments.begin() + static_cast<std::ptrdiff_t>(position),
                      {marker, payload});
    };
  };
  const auto set = [](std::size_t segment, std::size_t offset, char value) {
    return [=](std::vector<JpegSegment>& segments) {
      segments[segment].payload.at(offset) = value;
    };
  };
  const std::vector<Damage> damages{
      {"EXIF", insert(0, kApplicationOne, std::string("Exif\0\0MM", 8))},
      {"XMP", insert(0, kApplicationOne, "http://ns.adobe.com/xap/1.0/")},
      {"ICC", insert(0, kApplicationTwo, "ICC_PROFILE")},
      {"a comment", insert(0, kComment, "made by")},
      {"an empty comment", insert(kScanSegment, kComment, "")},
      {"a JFIF thumbnail", insert(0, kApplicationZero, jfif(2))},
      {"a JFIF extension", insert(0, kApplicationZero, std::string("JFXX\0\x10", 6))},
      {"a short JFIF header", insert(0, kApplicationZero, jfif(0).substr(0, 9))},
      {"a JFIF header after another segment", insert(1, kApplicationZero, jfif(0))},
      {"two JFIF headers",
       [](std::vector<JpegSegment>& segments) {
         segments.insert(segments.begin(), 2, {kApplicationZero, jfif(0)});
       }},
      {"a progressive frame",
       [](std::vector<JpegSegment>& segments) {
         segments[kFrameSegment].marker = kProgressiveFrame;
       }},
      {"an arithmetic frame",
       [](std::vector<JpegSegment>& segments) {
         segments[kFrameSegment].marker = kArithmeticFrame;
       }},
      {"arithmetic tables", insert(1, kArithmeticTables, "\x10")},
      {"a second frame",
       [](std::vector<JpegSegment>& segments) {
         segments.insert(segments.begin() + kFrameSegment, segments[kFrameSegment]);
       }},
      {"12-bit samples", set(kFrameSegment, 0, 12)},
      {"another height", set(kFrameSegment, 1, 2)},
      {"another width", set(kFrameSegment, 4, 1)},
      {"4:4:4", set(kFrameSegment, 7, 0x11)},
      {"4:2:2", set(kFrameSegment, 7, 0x21)},
      {"one component",
       [](std::vector<JpegSegment>& segments) {
         segments[kFrameSegment].payload.resize(9);
         segments[kFrameSegment].payload[5] = 1;
       }},
      {"an empty frame header",
       [](std::vector<JpegSegment>& segments) { segments[kFrameSegment].payload.clear(); }},
      {"two-byte quantization values", set(kQuantizationSegment, 0, 0x10)},
      {"a cut quantization table",
       [](std::vector<JpegSegment>& segments) {
         segments[kQuantizationSegment].payload.pop_back();
       }},
      {"a Huffman table with more codes than values", set(kHuffmanSegment, 1, 2)},
      {"a partial scan", set(kScanSegment, 8, 5)},
      {"a scan of another component", set(kScanSegment, 1, 9)},
      {"an empty scan header",
       [](std::vector<JpegSegment>& segments) { segments[kScanSegment].payload.clear(); }},
      {"no frame",
       [](std::vector<JpegSegment>& segments) {
         segments.erase(segments.begin() + kFrameSegment);
       }},
      {"no quantization table",
       [](std::vector<JpegSegment>& segments) {
         segments.erase(segments.begin() + kQuantizationSegment);
       }},
      {"no Huffman table",
       [](std::vector<JpegSegment>& segments) {
         segments.erase(segments.begin() + kHuffmanSegment);
       }},
      {"a line count segment", insert(kScanSegment, kLineCount, std::string("\1\0", 2))},
  };
  for (const Damage& damage : damages) {
    auto segments = picture_segments();
    damage.edit(segments);
    require(!accepted(jpeg_of(segments, picture_scan(1))),
            "rejects " + std::string(damage.what));
  }
}

void test_rejected_bytes() {
  const std::string picture = test_picture(7);
  // Cut anywhere, the picture is rejected and nothing is read past its end.
  for (std::size_t size = 0; size < picture.size(); ++size) {
    require(!accepted(picture.substr(0, size)), "rejects a picture cut at any byte");
  }
  require(!accepted(picture + '\0'), "rejects one trailing byte");
  require(!accepted(picture + picture), "rejects a second image");
  require(!accepted('\0' + picture), "rejects bytes before the image");
  require(!accepted(jpeg_of(picture_segments(), "")), "rejects a scan without data");

  // A second scan, as a progressive or multi-scan picture has.
  const auto segments = picture_segments();
  auto scan_alone = jpeg_of({segments[kScanSegment]}, picture_scan(2));
  scan_alone = scan_alone.substr(2);
  require(!accepted(picture.substr(0, picture.size() - 2) + scan_alone),
          "rejects a second scan");

  // Every segment length from none to past the end of the file.
  for (int length = 0; length <= 0xFFFF; length += 0x101) {
    std::string damaged = picture;
    damaged[4] = static_cast<char>(length >> 8);
    damaged[5] = static_cast<char>(length & 0xFF);
    require(!accepted(damaged), "rejects a segment with a false length");
  }
}

}  // namespace

int main() {
  try {
    test_accepted_forms();
    test_rejected_segments();
    test_rejected_bytes();
  } catch (const std::exception& error) {
    std::cerr << "FAIL: " << error.what() << '\n';
    return 1;
  }
  std::cout << "face snapshot JPEG tests passed\n";
  return 0;
}
