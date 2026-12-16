// A window's face frames come from the window's own decode
// (visual_entity_frame_decoder.hpp): the tracker's frames do not change by a
// byte, the face frames are every stride-th frame of the same decode at
// their own size, and an error while one is examined reaches the caller.
// Needs a real ffmpeg ($SVP_FFMPEG or PATH), so it skips without one.

#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/visual_entity_frame_decoder.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace svp::vision;

constexpr int kRasterWidth = 64;
constexpr int kRasterHeight = 36;
// Larger than the raster, as a face frame is.
constexpr int kFaceWidth = 128;
constexpr int kFaceHeight = 72;
constexpr std::size_t kStride = 2;
constexpr std::int64_t kIntervalUs = 333'333;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

std::vector<std::int64_t> ticks(std::int64_t start_us, std::size_t count) {
  std::vector<std::int64_t> timestamps;
  for (std::size_t index = 0; index < count; ++index) {
    timestamps.push_back(start_us + static_cast<std::int64_t>(index) * kIntervalUs);
  }
  return timestamps;
}

using Picture = std::vector<std::uint8_t>;

std::vector<Picture> pictures(const DecodedCanonicalFrames& decoded) {
  std::vector<Picture> result;
  for (const auto& frame : decoded.frames) {
    Picture picture;
    for (const auto& pixel : frame.pixels) {
      picture.insert(picture.end(), {pixel.r, pixel.g, pixel.b});
    }
    result.push_back(std::move(picture));
  }
  return result;
}

struct Clip {
  std::filesystem::path path;
  std::filesystem::path ffmpeg;

  DecodedCanonicalFrames window(int width, int height,
                                const std::vector<std::int64_t>& timestamps_us) const {
    svp::media::MediaIngestPlan plan;
    plan.source_path = path;
    return decode_visual_entity_window(plan, ffmpeg, width, height, timestamps_us);
  }
};

WindowFaceFrames face_frames(std::size_t ticks_in_window, std::vector<Picture>& into) {
  return {.width = kFaceWidth,
          .height = kFaceHeight,
          .stride = kStride,
          .count = (ticks_in_window + kStride - 1) / kStride,
          .on_frame = [&into](std::span<const std::uint8_t> rgb) {
            into.emplace_back(rgb.begin(), rgb.end());
          }};
}

void one_decode_gives_both(const Clip& clip) {
  // From the start of the clip, and from between two of its frames.
  for (const std::int64_t start_us : {std::int64_t{0}, std::int64_t{1'100'000}}) {
    for (const std::size_t count : {std::size_t{2}, std::size_t{7}, std::size_t{8}}) {
      const auto timestamps = ticks(start_us, count);
      const auto plain = clip.window(kRasterWidth, kRasterHeight, timestamps);
      require(plain.decoding_succeeded && plain.frames.size() == count, "the clip decodes");
      const auto at_face_size = pictures(clip.window(kFaceWidth, kFaceHeight, timestamps));
      std::vector<Picture> expected;
      for (std::size_t index = 0; index < count; index += kStride) {
        expected.push_back(at_face_size.at(index));
      }

      std::vector<Picture> shared;
      svp::media::MediaIngestPlan plan;
      plan.source_path = clip.path;
      const auto with_faces = decode_visual_entity_window_with_faces(
          plan, clip.ffmpeg, kRasterWidth, kRasterHeight, timestamps, face_frames(count, shared));
      require(with_faces.decoding_succeeded && pictures(with_faces) == pictures(plain),
              "the tracker's frames are the ones it gets without faces");
      require(shared == expected, "the face frames are the window's every second frame");

      std::vector<Picture> alone;
      (void)decode_window_face_frames(clip.path, clip.ffmpeg, timestamps, face_frames(count, alone));
      require(alone == expected, "and the same when faces are all the window decodes");
    }
  }
}

// A copy of the clip whose picture at one second stands still for two more, as
// in a video of variable frame rate.
class HeldClip {
 public:
  explicit HeldClip(const Clip& clip)
      : path_(std::filesystem::temp_directory_path() / "svp-window-face-frames-held.mov") {
    const std::string command = "'" + clip.ffmpeg.string() + "' -nostdin -v error -y -i '" +
                                clip.path.string() +
                                "' -vf 'setpts=PTS+gte(T\\,1)*2/TB' -fps_mode passthrough"
                                " -c:v mjpeg -q:v 2 '" + path_.string() + "'";
    require(std::system(command.c_str()) == 0, "the clip with a still is written");
  }
  ~HeldClip() {
    std::error_code ignored;
    std::filesystem::remove(path_, ignored);
  }
  HeldClip(const HeldClip&) = delete;
  HeldClip& operator=(const HeldClip&) = delete;
  [[nodiscard]] const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

// Where the source has a gap, ffmpeg repeats pictures or starts late. A face
// frame must still be the picture the tracker got for the same sample.
void a_still_keeps_faces_with_the_tracker(const Clip& clip) {
  const HeldClip held_file(clip);
  const Clip held{.path = held_file.path(), .ffmpeg = clip.ffmpeg};
  for (const std::int64_t start_us : {0, 500'000, 1'100'000, 2'000'000, 2'700'000}) {
    for (const std::size_t count : {std::size_t{7}, std::size_t{8}}) {
      const auto timestamps = ticks(start_us, count);
      const auto at_face_size = pictures(held.window(kFaceWidth, kFaceHeight, timestamps));
      std::vector<Picture> expected;
      for (std::size_t index = 0; index < at_face_size.size(); index += kStride) {
        expected.push_back(at_face_size[index]);
      }
      require(!expected.empty(), "the clip with a still decodes");
      std::vector<Picture> shared;
      svp::media::MediaIngestPlan plan;
      plan.source_path = held.path;
      (void)decode_visual_entity_window_with_faces(plan, held.ffmpeg, kRasterWidth, kRasterHeight,
                                                   timestamps, face_frames(count, shared));
      std::vector<Picture> alone;
      (void)decode_window_face_frames(held.path, held.ffmpeg, timestamps, face_frames(count, alone));
      require(shared == expected && alone == expected,
              "face frames stay with the tracker's samples around a still, from " +
                  std::to_string(start_us) + " us");
    }
  }
}

void an_error_reaches_the_caller(const Clip& clip) {
  const auto timestamps = ticks(0, 8);
  for (const bool tracked : {true, false}) {
    WindowFaceFrames faces{.width = kFaceWidth,
                           .height = kFaceHeight,
                           .stride = kStride,
                           .count = 4,
                           .on_frame = [](std::span<const std::uint8_t>) {
                             throw std::domain_error("examining failed");
                           }};
    bool rethrown = false;
    try {
      if (tracked) {
        svp::media::MediaIngestPlan plan;
        plan.source_path = clip.path;
        (void)decode_visual_entity_window_with_faces(plan, clip.ffmpeg, kRasterWidth,
                                                     kRasterHeight, timestamps, faces);
      } else {
        (void)decode_window_face_frames(clip.path, clip.ffmpeg, timestamps, faces);
      }
    } catch (const std::domain_error&) {
      rethrown = true;
    }
    require(rethrown, "an error while a face frame is examined is rethrown");
  }
}

// Past the end of the clip nothing decodes: the face frames stop, and the
// missing ones are the caller's to notice.
void frames_past_the_end_are_missing(const Clip& clip) {
  constexpr std::int64_t kPastEndUs = 3'600'000'000;
  std::vector<Picture> seen;
  (void)decode_window_face_frames(clip.path, clip.ffmpeg, ticks(kPastEndUs, 4), face_frames(4, seen));
  require(seen.empty(), "no face frame comes from past the end");
}

}  // namespace

int main() {
  const char* configured = std::getenv("SVP_FFMPEG");
  const std::filesystem::path ffmpeg = configured != nullptr ? configured : "ffmpeg";
  if (!ffmpeg_executable_available(ffmpeg)) {
    std::cout << "Skipping: decoding the fixture clip needs ffmpeg ($SVP_FFMPEG or PATH)\n";
    return 0;
  }
  try {
    const Clip clip{.path = SVP_FACE_FIXTURE_CLIP, .ffmpeg = ffmpeg};
    one_decode_gives_both(clip);
    a_still_keeps_faces_with_the_tracker(clip);
    an_error_reaches_the_caller(clip);
    frames_past_the_end_are_missing(clip);
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All window face frame tests passed.\n";
  return 0;
}
