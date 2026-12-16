// The time each decode states for a source frame, proven on real decodes: the
// source frame found at that time has the very pixels the decode returned.
// The clips have a seek between frames, a variable frame rate, a video that
// starts after the container, and timebases of three containers. Needs a real
// ffmpeg with its ffprobe ($SVP_FFMPEG or PATH), so it skips without one.

#include "svp/media/media_probe.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/visual_entity_frame_decoder.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::vision;

constexpr int kWidth = 64;
constexpr int kHeight = 36;
constexpr std::int64_t kIntervalUs = 250'000;
constexpr std::size_t kWindowFrames = 8;
constexpr std::size_t kFaceStride = 3;
// A seek this far before a frame's time still finds that frame and no earlier
// one: it covers the rounding to microseconds, and is far below the distance
// of two frames.
constexpr std::int64_t kBeforeFrameUs = 1'000;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

bool same_pixels(const std::vector<Srgb8Pixel>& left, const std::vector<Srgb8Pixel>& right) {
  if (left.size() != right.size()) return false;
  for (std::size_t index = 0; index < left.size(); ++index) {
    if (left[index].r != right[index].r || left[index].g != right[index].g ||
        left[index].b != right[index].b) {
      return false;
    }
  }
  return true;
}

class Clip {
 public:
  Clip(fs::path path, fs::path ffmpeg, const fs::path& ffprobe)
      : ffmpeg_(std::move(ffmpeg)),
        plan_(svp::media::build_media_ingest_plan(
            path, svp::media::probe_media_with_ffprobe(path, ffprobe))) {}

  [[nodiscard]] const svp::media::MediaIngestPlan& plan() const { return plan_; }
  [[nodiscard]] const fs::path& ffmpeg() const { return ffmpeg_; }

  [[nodiscard]] SourceFrameTime source_time(const std::optional<DecoderFrameTime>& time) const {
    require(time.has_value(), "the decoder states a time");
    const auto source = source_frame_time(*time, plan_.probe, plan_.primary_video_stream);
    require(source.has_value(), "and it is one of the video stream");
    return *source;
  }

  // The picture of the first source frame at or after `seek_us`.
  [[nodiscard]] std::vector<Srgb8Pixel> seek(std::int64_t seek_us,
                                             std::optional<DecoderFrameTime>& time) const {
    std::string error;
    auto pixels =
        decode_rgb_frame_at(ffmpeg_, plan_.source_path, seek_us, kWidth, kHeight, error, &time);
    require(!pixels.empty(), "the clip decodes: " + error);
    return pixels;
  }

  // Finds the frame at `time` again, by that time alone.
  void require_frame(const SourceFrameTime& time, const std::vector<Srgb8Pixel>& pixels) const {
    const auto& stream = plan_.primary_video_stream.timing;
    const auto& timebase = stream.timebase;
    const std::int64_t stream_start_us =
        stream.start_pts * timebase.numerator * 1'000'000 / timebase.denominator;
    const std::int64_t seek_us = stream_start_us + time.pts_us -
                                 plan_.probe.container_start_us.value_or(0) - kBeforeFrameUs;
    std::optional<DecoderFrameTime> found;
    const auto again = seek(std::max<std::int64_t>(seek_us, 0), found);
    require(source_time(found).pts == time.pts, "the same frame is at that time");
    require(same_pixels(again, pixels), "and it has the same pixels");
  }

 private:
  fs::path ffmpeg_;
  svp::media::MediaIngestPlan plan_;
};

std::vector<std::int64_t> ticks(std::int64_t start_us) {
  std::vector<std::int64_t> timestamps;
  for (std::size_t index = 0; index < kWindowFrames; ++index) {
    timestamps.push_back(start_us + static_cast<std::int64_t>(index) * kIntervalUs);
  }
  return timestamps;
}

// How many sampling times got different frames from a window and from a seek.
std::size_t check_clip(const Clip& clip) {
  std::size_t different = 0;
  for (const std::int64_t start_us : {std::int64_t{0}, std::int64_t{1'100'000}}) {
    const auto timestamps = ticks(start_us);
    const auto window = decode_visual_entity_window(clip.plan(), clip.ffmpeg(), kWidth, kHeight,
                                                    timestamps);
    require(window.decoding_succeeded && window.frames.size() > 1, "the window decodes");
    std::int64_t previous_us = 0;
    for (const auto& frame : window.frames) {
      const auto time = clip.source_time(frame.decoder_time);
      require(time.pts_us >= previous_us, "a window's source frames are in order");
      previous_us = time.pts_us;
      clip.require_frame(time, frame.pixels);
      std::optional<DecoderFrameTime> seek_time;
      const auto pixels = clip.seek(frame.timestamp_us, seek_time);
      const auto sought = clip.source_time(seek_time);
      clip.require_frame(sought, pixels);
      if (sought.pts != time.pts) ++different;
    }

    // Asking for the times changes no picture.
    std::vector<std::size_t> all;
    for (std::size_t index = 0; index < window.frames.size(); ++index) all.push_back(index);
    const auto untimed = decode_visual_entity_window_outputs(
        clip.plan().source_path, clip.ffmpeg(), kWidth, kHeight, timestamps, all);
    require(untimed.size() == window.frames.size(), "the window decodes without times");
    for (const std::size_t index : all) {
      require(same_pixels(untimed[index].pixels, window.frames[index].pixels),
              "a picture is the same without its time");
    }

    // Face frames without a tracker are the same source frames.
    const std::size_t samples = (kWindowFrames + kFaceStride - 1) / kFaceStride;
    std::size_t examined = 0;
    const auto face_times = decode_window_face_frames(
        clip.plan().source_path, clip.ffmpeg(), timestamps,
        {.width = kWidth,
         .height = kHeight,
         .stride = kFaceStride,
         .count = samples,
         .on_frame = [&examined](std::span<const std::uint8_t>) { ++examined; }});
    require(face_times.size() == samples, "every planned face frame has an entry");
    for (std::size_t sample = 0; sample < examined; ++sample) {
      require(face_times[sample] == window.frames.at(sample * kFaceStride).decoder_time,
              "a face frame has its window frame's time");
    }
  }
  return different;
}

class TemporaryFolder {
 public:
  TemporaryFolder() : path_(fs::temp_directory_path() / "svp-source-frame-time-decode") {
    fs::remove_all(path_);
    fs::create_directories(path_);
  }
  ~TemporaryFolder() {
    std::error_code ignored;
    fs::remove_all(path_, ignored);
  }
  TemporaryFolder(const TemporaryFolder&) = delete;
  TemporaryFolder& operator=(const TemporaryFolder&) = delete;
  [[nodiscard]] const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

// The clip with every fourth and fifth frame gone, starting 0.7 s after a
// sound that starts at zero.
fs::path write_uneven_clip(const fs::path& ffmpeg, const fs::path& clip, const fs::path& output) {
  const std::string command =
      "'" + ffmpeg.string() + "' -nostdin -v error -y -itsoffset 0.7 -i '" + clip.string() +
      "' -f s16le -ar 8000 -ac 1 -t 4 -i /dev/zero -map 0:v:0 -map 1:a:0"
      " -vf 'select=lt(mod(n\\,5)\\,3)' -fps_mode passthrough"
      " -c:v mjpeg -q:v 2 -c:a pcm_s16le '" + output.string() + "'";
  require(std::system(command.c_str()) == 0, "the uneven clip is written");
  return output;
}

}  // namespace

int main() {
  const char* configured = std::getenv("SVP_FFMPEG");
  const fs::path ffmpeg = configured != nullptr ? configured : "ffmpeg";
  const fs::path ffprobe =
      ffmpeg.has_parent_path() ? ffmpeg.parent_path() / "ffprobe" : fs::path("ffprobe");
  if (!ffmpeg_executable_available(ffmpeg) || !ffmpeg_executable_available(ffprobe)) {
    std::cout << "Skipping: decoding the fixture clip needs ffmpeg ($SVP_FFMPEG or PATH)\n";
    return 0;
  }
  try {
    const fs::path fixture = SVP_SOURCE_TIME_FIXTURE_CLIP;
    const TemporaryFolder folder;
    std::size_t different = check_clip(Clip(fixture, ffmpeg, ffprobe));
    for (const char* name : {"uneven.mov", "uneven.mkv"}) {
      const Clip uneven(write_uneven_clip(ffmpeg, fixture, folder.path() / name), ffmpeg, ffprobe);
      different += check_clip(uneven);
    }
    require(different > 0, "one sampling time can stand for two source frames");
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All source frame time tests passed.\n";
  return 0;
}
