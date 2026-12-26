#include "svp/vision/canonical_frame_input.hpp"

#include "source_frames_output.hpp"
#include "multi_output_command.hpp"
#include "svp/media/canonical_timing.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace svp::vision {
namespace {

// A seek that lands within this margin of the end of the file is clamped
// back so ffmpeg does not seek past the last decodable frame.
constexpr std::int64_t kEndMarginUs = 100000;  // 100 ms

bool ffmpeg_is_available(const std::filesystem::path& ffmpeg_path) {
  if (ffmpeg_path.empty()) {
    return false;
  }
  if (ffmpeg_path.has_parent_path()) {
    return std::filesystem::exists(ffmpeg_path);
  }

  const char* path_env = std::getenv("PATH");
  if (path_env == nullptr) {
    return false;
  }

  std::string paths(path_env);
  std::size_t start = 0;
  while (start <= paths.size()) {
    const std::size_t end = paths.find(':', start);
    const std::string entry =
        paths.substr(start, end == std::string::npos ? std::string::npos : end - start);
    if (!entry.empty() &&
        std::filesystem::exists(std::filesystem::path(entry) / ffmpeg_path)) {
      return true;
    }
    if (end == std::string::npos) {
      break;
    }
    start = end + 1;
  }
  return false;
}

std::string shell_quote(const std::filesystem::path& path) {
  std::string quoted = "'";
  for (const char c : path.string()) {
    if (c == '\'') {
      quoted += "'\\''";
    } else {
      quoted += c;
    }
  }
  quoted += "'";
  return quoted;
}

std::string microseconds_to_seek_string(std::int64_t us) {
  const std::int64_t seconds = us / 1000000;
  const std::int64_t fraction = us % 1000000;
  std::ostringstream oss;
  oss << seconds << "." << std::setw(6) << std::setfill('0') << fraction;
  return oss.str();
}

std::string frame_id(int index) {
  std::ostringstream oss;
  oss << "frame_" << std::setw(6) << std::setfill('0') << (index + 1);
  return oss.str();
}

// The outputs of the command that decodes one frame.
constexpr std::size_t kPixelsOutput = 0;
constexpr detail::SourceFramesOutputs kSourceFramesOutputs{.pictures = 1, .packets = 2};
constexpr std::size_t kOutputs = 3;

// A seek to a presentation time (RC2 §7). ffmpeg reads -ss from the start of
// the whole file, the earliest start of any of its streams, which is earlier
// than the presentation start when the video starts after another stream, and
// its -seek_timestamp still adds that start for some containers. So the seek
// goes that far into the file, which never passes the frame because no stream
// starts after the video, keeps the source's own timestamps (-copyts), and
// selects the first frame at or after the video stream's start plus that
// time. The margin covers rounding the stream start and the time to whole
// microseconds, at most half a microsecond each; neighbouring frames are much
// further apart.
constexpr std::int64_t kFrameTimeMarginUs = 2;

std::string signed_seconds(std::int64_t us) {
  return (us < 0 ? "-" : "") + microseconds_to_seek_string(us < 0 ? -us : us);
}

struct SeekOptions {
  std::string input;
  std::string filter_prefix;
};

// `select_from_us`, when given, is the time on the source's own clock of the
// first frame to take.
SeekOptions seek_options(std::int64_t seek_us, std::optional<std::int64_t> select_from_us) {
  SeekOptions options{.input = " -ss " + microseconds_to_seek_string(seek_us)};
  if (!select_from_us) return options;
  options.input = " -copyts" + options.input;
  options.filter_prefix =
      "select=gte(t\\," + signed_seconds(*select_from_us - kFrameTimeMarginUs) + "),";
  return options;
}

// A frame's time on the source's own clock, in microseconds.
std::optional<std::int64_t> source_clock_us(const std::optional<SourceFrameId>& frame) {
  if (!frame || frame->timebase.numerator <= 0 || frame->timebase.denominator <= 0) {
    return std::nullopt;
  }
  const std::int64_t magnitude =
      media::pts_to_microseconds(frame->pts < 0 ? -frame->pts : frame->pts, frame->timebase);
  return frame->pts < 0 ? -magnitude : magnitude;
}

// `out_decode_start_us`, when given, receives the time on the source's own
// clock of the first frame ffmpeg decoded: where its decoding started.
std::vector<Srgb8Pixel> decode_frame_at(const std::filesystem::path& ffmpeg_path,
                                         const std::filesystem::path& source_path,
                                         std::int64_t seek_us,
                                         int width,
                                         int height,
                                         std::string& out_error,
                                         std::optional<SourceFrameId>* out_source_frame,
                                         std::optional<std::int64_t> select_from_us = {},
                                         std::optional<std::int64_t>* out_decode_start_us =
                                             nullptr) {
  const SeekOptions seek = seek_options(seek_us, select_from_us);
  const std::string cmd =
      shell_quote(ffmpeg_path) +
      detail::source_frames_input_options() +
      seek.input +
      " -i " + shell_quote(source_path) +
      " -vf " + shell_quote(seek.filter_prefix + "scale=" + std::to_string(width) + ":" +
                            std::to_string(height)) +
      " -vframes 1" +
      detail::source_frames_output_options(kSourceFramesOutputs) +
      " -f rawvideo"
      " -pix_fmt rgb24"
      " pipe:1" +
      detail::source_frames_redirect(kSourceFramesOutputs);

  const std::size_t expected_bytes =
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3;
  std::vector<std::uint8_t> raw_bytes(expected_bytes);
  std::size_t bytes_read = 0;
  int exit_code = 0;
  std::optional<SourceFrameId> source_frame;
  try {
    detail::MultiOutputCommand command(cmd, kOutputs);
    detail::SourceFramesReader source_frames(command, kSourceFramesOutputs);
    bytes_read = command.read(kPixelsOutput, raw_bytes.data(), expected_bytes);
    source_frame = detail::source_frame_at(source_frames.finish(), 0);
    if (out_decode_start_us != nullptr && source_frame) {
      *out_decode_start_us = source_clock_us(
          detail::first_decoded_frame(source_frames.packets(), source_frame->timebase));
    }
    exit_code = command.wait();
  } catch (const std::runtime_error& error) {
    out_error = std::string("failed to start ffmpeg: ") + error.what();
    return {};
  }

  if (bytes_read != expected_bytes) {
    out_error = "short read: got " + std::to_string(bytes_read) + "/" +
                std::to_string(expected_bytes) + " bytes (ffmpeg exit " +
                std::to_string(exit_code) + ")";
    return {};
  }

  if (exit_code != 0) {
    out_error = "ffmpeg exited with status " + std::to_string(exit_code);
    return {};
  }
  if (out_source_frame != nullptr) *out_source_frame = source_frame;

  std::vector<Srgb8Pixel> pixels;
  pixels.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  for (std::size_t i = 0; i < raw_bytes.size(); i += 3) {
    pixels.push_back({raw_bytes[i], raw_bytes[i + 1], raw_bytes[i + 2]});
  }
  return pixels;
}

// A seek into a file without an index, such as an MPEG transport or program
// stream, can land past the keyframe before a frame, so decoding starts at a
// later keyframe and the frame is skipped. The frame found is the first at or
// after the time asked for when it is no later than that time, or when
// decoding started no later than it. Otherwise the seek starts this much
// earlier, then twice as far each time, until decoding starts early enough or
// starts at the beginning of the file.
constexpr std::int64_t kSeekBackoffUs = 1'000'000;

std::vector<Srgb8Pixel> decode_frame_at_source_time(const std::filesystem::path& ffmpeg_path,
                                                     const std::filesystem::path& source_path,
                                                     std::int64_t video_start,
                                                     std::int64_t pts_us,
                                                     int width,
                                                     int height,
                                                     std::string& out_error,
                                                     std::optional<SourceFrameId>* out_source_frame) {
  const std::int64_t wanted = video_start + pts_us;
  std::int64_t seek_us = pts_us;
  std::int64_t backoff_us = kSeekBackoffUs;
  for (;;) {
    std::optional<SourceFrameId> found;
    std::optional<std::int64_t> decode_start_us;
    std::vector<Srgb8Pixel> pixels = decode_frame_at(ffmpeg_path, source_path, seek_us, width,
                                                     height, out_error, &found, wanted,
                                                     &decode_start_us);
    const std::optional<std::int64_t> found_us = source_clock_us(found);
    const bool nothing_skipped = (found_us && *found_us <= wanted + kFrameTimeMarginUs) ||
                                 (decode_start_us && *decode_start_us <= wanted);
    if (pixels.empty() || !found_us || nothing_skipped || seek_us == 0) {
      if (out_source_frame != nullptr) *out_source_frame = found;
      return pixels;
    }
    seek_us = std::max<std::int64_t>(pts_us - backoff_us, 0);
    backoff_us *= 2;
  }
}

}  // namespace

bool ffmpeg_executable_available(const std::filesystem::path& ffmpeg_path) {
  return ffmpeg_is_available(ffmpeg_path);
}

std::vector<Srgb8Pixel> decode_rgb_frame_at(
    const std::filesystem::path& ffmpeg_path,
    const std::filesystem::path& source_path,
    std::int64_t seek_us,
    int width,
    int height,
    std::string& out_error,
    std::optional<SourceFrameId>* out_source_frame) {
  return decode_frame_at(ffmpeg_path, source_path, seek_us, width, height,
                         out_error, out_source_frame);
}

std::int64_t video_start_us(const media::MediaIngestPlan& plan) {
  const media::StreamTiming& timing = plan.primary_video_stream.timing;
  if (timing.start_pts == 0) return 0;
  const std::int64_t magnitude = media::pts_to_microseconds(
      timing.start_pts < 0 ? -timing.start_pts : timing.start_pts, timing.timebase);
  return timing.start_pts < 0 ? -magnitude : magnitude;
}

std::vector<Srgb8Pixel> decode_rgb_frame_at_source_time(
    const std::filesystem::path& ffmpeg_path,
    const std::filesystem::path& source_path,
    std::int64_t video_start,
    std::int64_t pts_us,
    int width,
    int height,
    std::string& out_error,
    std::optional<SourceFrameId>* out_source_frame) {
  return decode_frame_at_source_time(ffmpeg_path, source_path, video_start, pts_us, width, height,
                                     out_error, out_source_frame);
}

std::vector<std::int64_t> deterministic_seek_timestamps_us(
    std::int64_t duration_us,
    int count) {
  if (count <= 0 || duration_us <= 0) {
    return {};
  }

  std::vector<std::int64_t> timestamps;
  timestamps.reserve(static_cast<std::size_t>(count));

  const std::int64_t safe_end =
      (duration_us > kEndMarginUs) ? (duration_us - kEndMarginUs) : duration_us;

  for (int i = 0; i < count; ++i) {
    const std::int64_t ts = safe_end * (2 * i + 1) / (2 * count);
    timestamps.push_back(ts);
  }
  return timestamps;
}

std::int64_t compute_media_duration_us(const media::MediaIngestPlan& plan) {
  const media::VideoStreamProbe& stream = plan.primary_video_stream;
  if (stream.timing.duration_pts.has_value() &&
      media::is_valid(stream.timing.timebase) &&
      stream.timing.timebase.numerator > 0) {
    return media::pts_to_microseconds(*stream.timing.duration_pts,
                                      stream.timing.timebase);
  }
  if (plan.probe.container_timing.has_value() &&
      plan.probe.container_timing->duration_pts.has_value() &&
      media::is_valid(plan.probe.container_timing->timebase) &&
      plan.probe.container_timing->timebase.numerator > 0) {
    return media::pts_to_microseconds(*plan.probe.container_timing->duration_pts,
                                      plan.probe.container_timing->timebase);
  }
  return 0;
}

DecodedCanonicalFrames decode_canonical_frames(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    FrameCatalog* frame_catalog) {
  return decode_frames_at_resolution(
      plan, ffmpeg_path,
      plan.canonical_raster.width,
      plan.canonical_raster.height,
      kCanonicalDecodedFrameCount,
      frame_catalog,
      kCanonicalFramePurpose);
}

DecodedCanonicalFrames decode_frames_at_resolution(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    int target_width,
    int target_height,
    int max_frames,
    FrameCatalog* frame_catalog,
    const std::string& purpose,
    FrameProgressCallback on_progress) {
  DecodedCanonicalFrames result;

  if (!ffmpeg_is_available(ffmpeg_path)) {
    result.decoding_attempted = false;
    result.skipped_reason = "ffmpeg not found at: " + ffmpeg_path.string();
    return result;
  }

  const std::int64_t duration_us = compute_media_duration_us(plan);

  if (duration_us <= 0) {
    result.decoding_attempted = false;
    result.skipped_reason =
        "video stream duration unknown; cannot compute deterministic seek timestamps";
    return result;
  }

  const int width = target_width;
  const int height = target_height;
  if (width <= 0 || height <= 0) {
    result.decoding_attempted = false;
    result.skipped_reason = "target frame dimensions are not positive";
    return result;
  }

  result.decoding_attempted = true;

  const int frame_count =
      max_frames > 0 ? max_frames : kCanonicalDecodedFrameCount;
  const std::vector<std::int64_t> timestamps =
      deterministic_seek_timestamps_us(duration_us, frame_count);

  return decode_frames_at_timestamps(plan, ffmpeg_path, width, height, timestamps,
                                      frame_catalog, purpose, on_progress);
}

namespace {

DecodedCanonicalFrames decode_frames_at(const media::MediaIngestPlan& plan,
                                        const std::filesystem::path& ffmpeg_path,
                                        int target_width,
                                        int target_height,
                                        const std::vector<std::int64_t>& timestamps_us,
                                        FrameCatalog* frame_catalog,
                                        const std::string& purpose,
                                        const FrameProgressCallback& on_progress,
                                        std::optional<std::int64_t> video_start) {
  DecodedCanonicalFrames result;

  if (!ffmpeg_is_available(ffmpeg_path)) {
    result.decoding_attempted = false;
    result.skipped_reason = "ffmpeg not found at: " + ffmpeg_path.string();
    return result;
  }

  const int width = target_width;
  const int height = target_height;
  if (width <= 0 || height <= 0) {
    result.decoding_attempted = false;
    result.skipped_reason = "target frame dimensions are not positive";
    return result;
  }

  result.decoding_attempted = true;
  result.frames_attempted = static_cast<int>(timestamps_us.size());

  for (int i = 0; i < static_cast<int>(timestamps_us.size()); ++i) {
    if (on_progress) {
      on_progress(i, static_cast<int>(timestamps_us.size()));
    }
    std::string decode_error;
    std::optional<SourceFrameId> source_frame;
    const std::int64_t timestamp_us = timestamps_us[static_cast<std::size_t>(i)];
    std::vector<Srgb8Pixel> pixels =
        video_start ? decode_frame_at_source_time(ffmpeg_path, plan.source_path, *video_start,
                                                  timestamp_us, width, height, decode_error,
                                                  &source_frame)
                    : decode_frame_at(ffmpeg_path, plan.source_path, timestamp_us, width, height,
                                      decode_error, &source_frame);
    if (pixels.empty()) {
      ++result.frames_missed;
      if (result.skipped_reason.empty()) {
        result.skipped_reason = "frame miss at " + std::to_string(timestamps_us[static_cast<std::size_t>(i)]) +
                                "us: " + decode_error;
      }
      continue;
    }

    const bool is_keyframe = result.frames.empty();
    std::string fid;
    std::size_t fidx = result.frames.size();
    if (frame_catalog) {
      fid = frame_catalog->register_frame(
          timestamps_us[static_cast<std::size_t>(i)],
          purpose, is_keyframe, source_frame);
      const auto idx = frame_catalog->get_frame_index(
          timestamps_us[static_cast<std::size_t>(i)]);
      if (idx.has_value())
        fidx = *idx;
    } else {
      fid = frame_id(static_cast<int>(result.frames.size()));
    }
    ColorRasterFrame frame{
        fid,
        timestamps_us[static_cast<std::size_t>(i)],
        width,
        height,
        is_keyframe,
        std::move(pixels),
    };
    frame.frame_index = fidx;
    frame.source_frame = source_frame;
    result.frames.push_back(std::move(frame));
  }

  if (on_progress) {
    on_progress(static_cast<int>(timestamps_us.size()),
                static_cast<int>(timestamps_us.size()));
  }

  result.frames_decoded = static_cast<int>(result.frames.size());

  if (result.frames.empty()) {
    result.decoding_succeeded = false;
    return result;
  }

  result.decoding_succeeded = true;
  return result;
}

}  // namespace

DecodedCanonicalFrames decode_frames_at_timestamps(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    int target_width,
    int target_height,
    const std::vector<std::int64_t>& timestamps_us,
    FrameCatalog* frame_catalog,
    const std::string& purpose,
    FrameProgressCallback on_progress) {
  return decode_frames_at(plan, ffmpeg_path, target_width, target_height, timestamps_us,
                          frame_catalog, purpose, on_progress, std::nullopt);
}

DecodedCanonicalFrames decode_frames_at_source_times(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    int target_width,
    int target_height,
    const std::vector<std::int64_t>& pts_us,
    FrameCatalog* frame_catalog,
    const std::string& purpose,
    FrameProgressCallback on_progress) {
  return decode_frames_at(plan, ffmpeg_path, target_width, target_height, pts_us, frame_catalog,
                          purpose, on_progress, video_start_us(plan));
}

DecodedCanonicalFrames decode_frames_at_timestamps_streaming(
    const media::MediaIngestPlan& plan,
    const std::filesystem::path& ffmpeg_path,
    int target_width,
    int target_height,
    const std::vector<std::int64_t>& timestamps_us,
    const std::function<void(const ColorRasterFrame&, std::size_t)>& on_frame,
    FrameCatalog* frame_catalog,
    const std::string& purpose) {
  DecodedCanonicalFrames result;

  if (!ffmpeg_is_available(ffmpeg_path)) {
    result.decoding_attempted = false;
    result.skipped_reason = "ffmpeg not found at: " + ffmpeg_path.string();
    return result;
  }

  const int width = target_width;
  const int height = target_height;
  if (width <= 0 || height <= 0) {
    result.decoding_attempted = false;
    result.skipped_reason = "target frame dimensions are not positive";
    return result;
  }

  result.decoding_attempted = true;
  result.frames_attempted = static_cast<int>(timestamps_us.size());

  for (int i = 0; i < static_cast<int>(timestamps_us.size()); ++i) {
    std::string decode_error;
    std::optional<SourceFrameId> source_frame;
    std::vector<Srgb8Pixel> pixels = decode_frame_at(
        ffmpeg_path,
        plan.source_path,
        timestamps_us[static_cast<std::size_t>(i)],
        width,
        height,
        decode_error,
        &source_frame);
    if (pixels.empty()) {
      ++result.frames_missed;
      if (result.skipped_reason.empty()) {
        result.skipped_reason =
            "frame miss at " +
            std::to_string(timestamps_us[static_cast<std::size_t>(i)]) +
            "us: " + decode_error;
      }
      continue;
    }

    std::string fid;
    std::size_t fidx = static_cast<std::size_t>(result.frames_decoded);
    if (frame_catalog) {
      fid = frame_catalog->register_frame(
          timestamps_us[static_cast<std::size_t>(i)],
          purpose, result.frames_decoded == 0, source_frame);
      const auto idx = frame_catalog->get_frame_index(
          timestamps_us[static_cast<std::size_t>(i)]);
      if (idx.has_value())
        fidx = *idx;
    } else {
      fid = frame_id(result.frames_decoded);
    }
    ColorRasterFrame frame{
        fid,
        timestamps_us[static_cast<std::size_t>(i)],
        width,
        height,
        result.frames_decoded == 0,
        std::move(pixels),
    };
    frame.frame_index = fidx;
    frame.source_frame = source_frame;
    on_frame(frame, fidx);
    ++result.frames_decoded;
  }

  result.decoding_succeeded = result.frames_decoded > 0;
  return result;
}

}  // namespace svp::vision
