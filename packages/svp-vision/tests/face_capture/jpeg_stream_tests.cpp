// A stream of JPEG files split by their structure, on made-up bytes.

#include "face_capture/jpeg_stream.hpp"
#include "face_test_support.hpp"

#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <algorithm>
#include <vector>

namespace {

using svp::vision::face_capture::FaceCaptureError;
using svp::vision::face_capture::split_jpeg_stream;
using face_test::rejects;
using face_test::require;
using Bytes = std::vector<std::uint8_t>;

Bytes joined(const std::vector<Bytes>& parts) {
  Bytes all;
  for (const Bytes& part : parts) all.insert(all.end(), part.begin(), part.end());
  return all;
}

const Bytes kStart{0xFF, 0xD8};
const Bytes kEnd{0xFF, 0xD9};
// A segment whose content looks like the end of a file and a new one.
const Bytes kMisleadingSegment{0xFF, 0xDB, 0x00, 0x06, 0xFF, 0xD9, 0xFF, 0xD8};
const Bytes kScan{0xFF, 0xDA, 0x00, 0x03, 0x01};
// Stuffed 0xFF, a restart marker, and data that ends in 0xD9.
const Bytes kScanData{0x12, 0xFF, 0x00, 0xD9, 0xFF, 0xD3, 0x77, 0xFF, 0x00, 0xD9};
const Bytes kPadding{0xFF, 0xFF};

void files_are_split_at_their_real_end() {
  const Bytes first = joined({kStart, kMisleadingSegment, kScan, kScanData, kEnd});
  const Bytes second = joined({kStart, kScan, {0x01}, kPadding, kEnd});
  // Two scans in one file.
  const Bytes third =
      joined({kStart, kScan, kScanData, kMisleadingSegment, kScan, kScanData, kEnd});
  const Bytes stream = joined({first, second, third});
  const auto files = split_jpeg_stream(stream);
  require(files.size() == 3 && std::ranges::equal(files[0], first) &&
              std::ranges::equal(files[1], second) && std::ranges::equal(files[2], third),
          "three files, whole");
  require(split_jpeg_stream({}).empty(), "nothing holds nothing");
}

void anything_else_is_refused() {
  const Bytes file = joined({kStart, kMisleadingSegment, kScan, kScanData, kEnd});
  for (std::size_t length = 1; length < file.size(); ++length) {
    require(rejects<FaceCaptureError>(
                [&] { (void)split_jpeg_stream(std::span(file).first(length)); }),
            "a file cut off after " + std::to_string(length) + " bytes");
  }
  for (const Bytes& bad : {joined({file, {0x00}}), joined({{0x00}, file}),
                           joined({kStart, kStart, kEnd}),
                           joined({kStart, {0xFF, 0xDB, 0x00, 0x01}, kEnd})}) {
    require(rejects<FaceCaptureError>([&] { (void)split_jpeg_stream(bad); }), "not JPEG");
  }
}

}  // namespace

int main() {
  return face_test::run([] {
    files_are_split_at_their_real_end();
    anything_else_is_refused();
  });
}
