// Snapshots encoded by a real ffmpeg ($SVP_FFMPEG or PATH). What needs none
// runs first; the rest prints "Skipping:" without one.

#include "face_test_support.hpp"

#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/face_capture/face_capture_policy.hpp"
#include "svp/vision/face_capture/face_snapshot_encoder.hpp"
#include "svp/vision/face_capture/face_window_outcome.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <random>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::vision::face_capture;
using face_test::rejects;
using face_test::require;
using Bytes = std::vector<std::uint8_t>;

constexpr std::size_t kPictureBytes =
    static_cast<std::size_t>(kSnapshotEdgePx) * kSnapshotEdgePx * 3;

// A smooth picture that differs by `seed`.
Bytes picture(int seed) {
  Bytes rgb;
  for (int y = 0; y < kSnapshotEdgePx; ++y) {
    for (int x = 0; x < kSnapshotEdgePx; ++x) {
      rgb.push_back(static_cast<std::uint8_t>((x * (seed + 1) / 2 + y) & 0xFF));
      rgb.push_back(static_cast<std::uint8_t>((y + seed * 9) & 0xFF));
      rgb.push_back(static_cast<std::uint8_t>((x * y / 64 + seed) & 0xFF));
    }
  }
  return rgb;
}

// Every value is either off or full: the hardest picture to compress, harder
// than any camera noise.
Bytes saturated_noise() {
  std::mt19937 random(1);
  Bytes rgb(kPictureBytes);
  for (std::uint8_t& value : rgb) value = (random() >> 31) != 0 ? 255 : 0;
  return rgb;
}

// Marker codes in front of the picture data, and the frame header's content.
struct Header {
  Bytes markers;
  Bytes frame;
};

Header header_of(const Bytes& jpeg) {
  constexpr std::uint8_t kStartOfScan = 0xDA;
  constexpr std::uint8_t kBaselineFrame = 0xC0;
  Header header;
  for (std::size_t at = 2; at + 4 <= jpeg.size();) {
    const std::uint8_t marker = jpeg[at + 1];
    const std::size_t length = (static_cast<std::size_t>(jpeg[at + 2]) << 8) | jpeg[at + 3];
    header.markers.push_back(marker);
    if (marker == kBaselineFrame) {
      header.frame.assign(jpeg.begin() + static_cast<std::ptrdiff_t>(at) + 4,
                          jpeg.begin() + static_cast<std::ptrdiff_t>(at + 2 + length));
    }
    if (marker == kStartOfScan) break;
    at += 2 + length;
  }
  return header;
}

void failures_are_face_capture_errors() {
  const std::vector<Bytes> one{picture(0)};
  require(encode_face_snapshots("/nonexistent/ffmpeg", {}).empty(),
          "no pictures need no ffmpeg");
  for (const char* program : {"/nonexistent/ffmpeg", "/usr/bin/false", "/usr/bin/true"}) {
    require(rejects<FaceCaptureError>([&] { (void)encode_face_snapshots(program, one); }),
            std::string("a program that is no ffmpeg: ") + program);
  }
  const std::vector<Bytes> short_picture{Bytes(kPictureBytes - 1)};
  require(rejects<std::invalid_argument>(
              [&] { (void)encode_face_snapshots("/nonexistent/ffmpeg", short_picture); }),
          "a picture of the wrong size");
}

void a_picture_does_not_depend_on_its_batch(const fs::path& ffmpeg) {
  std::vector<Bytes> pictures;
  for (int seed = 0; seed < 40; ++seed) pictures.push_back(picture(seed));
  const auto together = encode_face_snapshots(ffmpeg, pictures);
  require(together.size() == pictures.size(), "one file per picture");
  for (const std::size_t index : {std::size_t{0}, std::size_t{7}, pictures.size() - 1}) {
    const auto alone = encode_face_snapshots(ffmpeg, std::span(pictures).subspan(index, 1));
    require(alone.size() == 1 && alone.front() == together[index],
            "the same bytes alone and in a batch");
  }
  require(together[0] != together[1], "in the order they were given");
}

void pictures_are_plain_baseline_jpegs(const fs::path& ffmpeg) {
  const std::vector<Bytes> one{picture(3)};
  const Header header = header_of(encode_face_snapshots(ffmpeg, one).front());
  constexpr std::uint8_t kComment = 0xFE;
  constexpr std::uint8_t kFirstApplication = 0xE0;
  constexpr std::uint8_t kLastApplication = 0xEF;
  for (const std::uint8_t marker : header.markers) {
    require(marker != kComment, "no comment");
    require(marker < kFirstApplication || marker > kLastApplication, "no application data");
  }
  // 8 bits; 256 rows; 256 columns; 3 parts, the first at twice the density.
  const Bytes expected{8, 1, 0, 1, 0, 3, 1, 0x22};
  require(header.frame.size() == 15 &&
              Bytes(header.frame.begin(), header.frame.begin() + 8) == expected &&
              header.frame[10] == 0x11 && header.frame[13] == 0x11,
          "baseline, 8-bit, 4:2:0");
}

void a_picture_over_the_limit_fails(const fs::path& ffmpeg) {
  const std::vector<Bytes> pictures{picture(0), saturated_noise()};
  require(rejects<FaceCaptureError>([&] { (void)encode_face_snapshots(ffmpeg, pictures); }),
          "too many bytes");
}

}  // namespace

int main() {
  return face_test::run([] {
    failures_are_face_capture_errors();
    const char* configured = std::getenv("SVP_FFMPEG");
    const fs::path ffmpeg = configured != nullptr ? configured : "ffmpeg";
    if (!svp::vision::ffmpeg_executable_available(ffmpeg)) {
      std::cout << "Skipping: encoding needs ffmpeg ($SVP_FFMPEG or PATH)\n";
      return;
    }
    a_picture_does_not_depend_on_its_batch(ffmpeg);
    pictures_are_plain_baseline_jpegs(ffmpeg);
    a_picture_over_the_limit_fails(ffmpeg);
  });
}
