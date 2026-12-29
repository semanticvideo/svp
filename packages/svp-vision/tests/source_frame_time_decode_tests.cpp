// The source frame each decode names, proven on real decodes: a read of the
// whole clip on the source's own clock finds a frame with that pts, and it
// has the very pixels the decode returned, and a decode at that frame's
// presentation time finds it again. The clips have seeks between
// frames, a variable frame rate, a video that starts after the sound, a clock
// that jumps, and a second video stream. Needs a real ffmpeg with its ffprobe
// ($SVP_FFMPEG or PATH), so it skips without one.

#include "svp/media/media_probe.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/visual_entity_frame_decoder.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using namespace svp::vision;

constexpr int kWidth = 64;
constexpr int kHeight = 36;
constexpr std::int64_t kIntervalUs = 250'000;
constexpr std::size_t kWindowFrames = 8;
constexpr std::size_t kFaceStride = 3;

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

  [[nodiscard]] SourceFrameTime source_time(const std::optional<SourceFrameId>& frame) const {
    require(frame.has_value(), "the decode names its source frame");
    const auto time = source_frame_time(*frame, plan_.primary_video_stream);
    require(time.has_value(),
            "pts " + std::to_string(frame->pts) + " of stream " +
                std::to_string(frame->stream_index) + " is one of the video stream in " +
                plan_.source_path.filename().string());
    return *time;
  }

  // The picture of the first source frame at or after `seek_us`.
  [[nodiscard]] std::vector<Srgb8Pixel> seek(std::int64_t seek_us,
                                             std::optional<SourceFrameId>& time) const {
    std::string error;
    auto pixels =
        decode_rgb_frame_at(ffmpeg_, plan_.source_path, seek_us, kWidth, kHeight, error, &time);
    require(!pixels.empty(), "the clip decodes: " + error);
    return pixels;
  }

  // A decode at the frame's presentation time (RC2 §7) returns that frame.
  void require_found_at_its_time(const SourceFrameTime& time,
                                 const std::vector<Srgb8Pixel>& pixels) const {
    std::optional<SourceFrameId> found;
    std::string error;
    const auto decoded = decode_rgb_frame_at_source_time(
        ffmpeg_, plan_.source_path, video_start_us(plan_), time.pts_us, kWidth, kHeight, error,
        &found);
    require(!decoded.empty(), "the clip decodes at a presentation time: " + error);
    require(found.has_value() && found->pts == time.pts,
            "the frame presented at " + std::to_string(time.pts_us) + " us in " +
                plan_.source_path.filename().string() + " is found at that time");
    require(same_pixels(decoded, pixels), "with its own pixels");
  }

  // Finds the source frame again, by its pts alone: with -copyts ffmpeg keeps
  // the source's own clock, and nothing is sought.
  void require_frame(const SourceFrameTime& time, const std::vector<Srgb8Pixel>& pixels) const {
    const std::string command =
        "'" + ffmpeg_.string() + "' -nostdin -v error -copyts -i '" + plan_.source_path.string() +
        "' -map 0:" + std::to_string(plan_.primary_video_stream.index) + " -vf 'select=eq(pts\\," +
        std::to_string(time.pts) + "),scale=" + std::to_string(kWidth) + ":" +
        std::to_string(kHeight) +
        "' -fps_mode passthrough -frames:v 1 -f rawvideo -pix_fmt rgb24 pipe:1";
    FILE* pipe = ::popen(command.c_str(), "r");
    require(pipe != nullptr, "the clip is read");
    std::vector<std::uint8_t> raw(static_cast<std::size_t>(kWidth) * kHeight * 3);
    const std::size_t count = std::fread(raw.data(), 1, raw.size(), pipe);
    (void)::pclose(pipe);
    require(count == raw.size(),
            "the source has a frame with pts " + std::to_string(time.pts) + " in " +
                plan_.source_path.filename().string());
    for (std::size_t index = 0; index < pixels.size(); ++index) {
      require(raw[3 * index] == pixels[index].r && raw[3 * index + 1] == pixels[index].g &&
                  raw[3 * index + 2] == pixels[index].b,
              "and it has the decoded picture's pixels");
    }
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

struct ClipCheck {
  // Sampling times for which a window and a seek gave different frames.
  std::size_t different = 0;
  // Pictures with and without a known source frame.
  std::size_t known = 0;
  std::size_t unknown = 0;
};

// The time of a picture's source frame, after finding that frame again.
std::optional<SourceFrameTime> checked_time(const Clip& clip,
                                            const std::optional<SourceFrameId>& frame,
                                            const std::vector<Srgb8Pixel>& pixels,
                                            ClipCheck& check) {
  if (!frame) {
    ++check.unknown;
    return std::nullopt;
  }
  ++check.known;
  const auto time = clip.source_time(frame);
  clip.require_frame(time, pixels);
  return time;
}

ClipCheck check_clip(const Clip& clip) {
  ClipCheck check;
  for (const std::int64_t start_us : {std::int64_t{0}, std::int64_t{1'100'000}}) {
    const auto timestamps = ticks(start_us);
    const auto window = decode_visual_entity_window(clip.plan(), clip.ffmpeg(), kWidth, kHeight,
                                                    timestamps);
    require(window.decoding_succeeded && window.frames.size() > 1, "the window decodes");
    std::int64_t previous_us = 0;
    for (const auto& frame : window.frames) {
      const auto time = checked_time(clip, frame.source_frame, frame.pixels, check);
      if (time) clip.require_found_at_its_time(*time, frame.pixels);
      if (time) {
        require(time->pts_us >= previous_us, "a window's source frames are in order");
        previous_us = time->pts_us;
      }
      std::optional<SourceFrameId> seek_frame;
      const auto pixels = clip.seek(frame.timestamp_us, seek_frame);
      const auto sought = checked_time(clip, seek_frame, pixels, check);
      if (time && sought && sought->pts != time->pts) ++check.different;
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
      require(face_times[sample] == window.frames.at(sample * kFaceStride).source_frame,
              "a face frame has its window frame's time");
    }
  }
  return check;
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

void run_ffmpeg(const fs::path& ffmpeg, const std::string& arguments) {
  const std::string command = "'" + ffmpeg.string() + "' -nostdin -v error -y " + arguments;
  require(std::system(command.c_str()) == 0, "ffmpeg writes a clip");
}

std::string quoted(const fs::path& path) { return "'" + path.string() + "'"; }

// The clip with every fourth and fifth frame gone, starting 0.7 s after a
// sound that starts at zero.
fs::path write_uneven_clip(const fs::path& ffmpeg, const fs::path& clip, const fs::path& output,
                           const std::string& codec) {
  run_ffmpeg(ffmpeg, "-itsoffset 0.7 -i " + quoted(clip) +
                         " -f s16le -ar 48000 -ac 1 -t 4 -i /dev/zero -map 0:v:0 -map 1:a:0"
                         " -vf 'fps=25,select=lt(mod(n\\,5)\\,3)' -fps_mode passthrough"
                         " -t 5 -c:v " + codec + " -q:v 2 " + quoted(output));
  return output;
}

// Two parts of the clip in one transport stream, the second half a minute on.
fs::path write_jumping_clip(const fs::path& ffmpeg, const fs::path& clip, const fs::path& folder) {
  const fs::path output = folder / "jump.ts";
  std::ofstream joined(output, std::ios::binary);
  for (const auto& [name, options] :
       {std::pair{"first.ts", "-t 1.5"}, std::pair{"second.ts", "-ss 1.5 -t 3.5 -output_ts_offset 30"}}) {
    const fs::path part = folder / name;
    run_ffmpeg(ffmpeg, "-i " + quoted(clip) + " " + options + " -an -c:v mpeg2video -r 25 -q:v 2 " +
                           quoted(part));
    joined << std::ifstream(part, std::ios::binary).rdbuf();
  }
  return output;
}

// With two video streams ffmpeg may read another one than the primary. Its
// frames are not the primary stream's, whatever their times are.
void another_streams_frames_are_not_claimed(const fs::path& ffmpeg, const fs::path& ffprobe,
                                            const fs::path& clip, const fs::path& output) {
  run_ffmpeg(ffmpeg, "-i " + quoted(clip) +
                         " -map 0:v:0 -map 0:v:0 -c copy -disposition:v:0 0"
                         " -disposition:v:1 default " + quoted(output));
  const Clip two(output, ffmpeg, ffprobe);
  std::optional<SourceFrameId> frame;
  (void)two.seek(0, frame);
  require(frame.has_value(), "the frame that was read is known");
  require(source_frame_time(*frame, two.plan().primary_video_stream).has_value() ==
              (frame->stream_index == two.plan().primary_video_stream.index),
          "it has a time only as a frame of the primary stream");
  require(frame->stream_index == 1, "ffmpeg read the default stream, which is not the primary");
}

// A time between two frames finds the later one with a single decode when
// the seek lands before it, rather than starting again from further back.
void a_time_between_frames_needs_one_decode(const fs::path& ffmpeg, const fs::path& ffprobe,
                                            const fs::path& clip, const fs::path& folder) {
  const fs::path runs = folder / "runs";
  const fs::path counting = folder / "counting-ffmpeg";
  {
    std::ofstream script(counting);
    script << "#!/bin/sh\necho run >> " << quoted(runs) << "\nexec " << quoted(ffmpeg)
           << " \"$@\"\n";
  }
  fs::permissions(counting, fs::perms::owner_all);
  const Clip source(clip, ffmpeg, ffprobe);
  constexpr std::int64_t kSeekUs = 1'100'000;
  std::optional<SourceFrameId> frame;
  const auto pixels = source.seek(kSeekUs, frame);
  const SourceFrameTime time = source.source_time(frame);
  // Half a millisecond before the frame: after the one before it at any rate
  // below 2000 frames a second.
  constexpr std::int64_t kBeforeUs = 500;
  std::optional<SourceFrameId> found;
  std::string error;
  const auto decoded = decode_rgb_frame_at_source_time(
      counting, source.plan().source_path, video_start_us(source.plan()), time.pts_us - kBeforeUs,
      kWidth, kHeight, error, &found);
  require(!decoded.empty() && found.has_value() && found->pts == frame->pts &&
              same_pixels(decoded, pixels),
          "a time just before a frame finds that frame: " + error);
  std::ifstream lines(runs);
  std::size_t count = 0;
  for (std::string line; std::getline(lines, line);) ++count;
  require(count == 1, "it takes one decode, not " + std::to_string(count));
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
    std::size_t different = 0;
    const auto check = [&](const fs::path& clip) {
      const ClipCheck result = check_clip(Clip(clip, ffmpeg, ffprobe));
      different += result.different;
      return result;
    };
    const auto uneven = [&](const char* name, const char* codec) {
      return check(write_uneven_clip(ffmpeg, fixture, folder.path() / name, codec));
    };
    for (const ClipCheck& result :
         {check(fixture), uneven("uneven.mov", "mjpeg"), uneven("uneven.mkv", "mjpeg"),
          uneven("uneven.ts", "mpeg2video"),
          check(write_jumping_clip(ffmpeg, fixture, folder.path()))}) {
      require(result.unknown == 0, "every picture's source frame is known");
    }
    // A program stream states a time for some of its frames only.
    require(uneven("uneven.mpg", "mpeg2video").known > 0, "a stated time is known");
    another_streams_frames_are_not_claimed(ffmpeg, ffprobe, fixture, folder.path() / "two.mp4");
    a_time_between_frames_needs_one_decode(ffmpeg, ffprobe, fixture, folder.path());
    require(different > 0, "one sampling time can stand for two source frames");
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All source frame time tests passed.\n";
  return 0;
}
