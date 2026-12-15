#include "svp/vision/visual_entity_frame_decoder.hpp"

#include "two_output_command.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <exception>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <thread>

#if !defined(_WIN32)
#include <sys/wait.h>
#endif

namespace svp::vision {
namespace {

std::string shell_quote(const std::filesystem::path& path) {
#if defined(_WIN32)
  std::string quoted = "\"";
  for (const char c : path.string()) {
    quoted += c == '\"' ? "\\\"" : std::string(1, c);
  }
  return quoted + "\"";
#else
  std::string quoted = "'";
  for (const char c : path.string()) {
    quoted += c == '\'' ? "'\\''" : std::string(1, c);
  }
  return quoted + "'";
#endif
}

std::string seconds(std::int64_t microseconds) {
  std::ostringstream value;
  value << microseconds / 1000000 << '.' << std::setw(6) << std::setfill('0')
        << microseconds % 1000000;
  return value.str();
}

FILE* open_pipe(const char* command) {
#if defined(_WIN32)
  return _popen(command, "rb");
#else
  return popen(command, "r");
#endif
}

bool close_pipe(FILE* pipe) {
#if defined(_WIN32)
  return _pclose(pipe) == 0;
#else
  const int status = pclose(pipe);
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

// Why the timestamps cannot be read as one window; empty when they can.
std::string cadence_problem(const std::vector<std::int64_t>& timestamps_us) {
  if (timestamps_us.size() <= 1) return {};
  const auto interval_us = timestamps_us[1] - timestamps_us[0];
  const bool uniform = interval_us > 0 &&
      std::adjacent_find(
          timestamps_us.begin() + 1, timestamps_us.end(),
          [interval_us](const auto left, const auto right) {
            return right - left != interval_us;
          }) == timestamps_us.end();
  return uniform ? std::string()
                 : "visual entity window timestamps must use a uniform cadence";
}

// The read every ffmpeg command of a window starts with. The seek comes from
// the window's first timestamp.
std::string window_input(const std::filesystem::path& source_path,
                         const std::filesystem::path& ffmpeg_path,
                         const std::vector<std::int64_t>& timestamps_us) {
  return shell_quote(ffmpeg_path) + " -v error -ss " + seconds(timestamps_us.front()) + " -i " +
         shell_quote(source_path);
}

std::string window_sampling(const std::vector<std::int64_t>& timestamps_us) {
  const std::int64_t start_us = timestamps_us.front();
  const std::int64_t duration_us =
      timestamps_us.size() > 1
          ? timestamps_us.back() - start_us +
                (timestamps_us[1] - timestamps_us[0])
          : 1;
  const double frames_per_second = timestamps_us.size() > 1
      ? 1000000.0 /
            static_cast<double>(timestamps_us[1] - timestamps_us[0])
      : 1.0;
  std::ostringstream sampling;
  sampling << " -t " << seconds(duration_us)
           << " -vf fps=" << std::setprecision(12) << frames_per_second;
  return sampling.str();
}

std::string quiet_errors() {
#if defined(_WIN32)
  return " 2>NUL";
#else
  return " 2>/dev/null";
#endif
}

// A window's frames on stdout. Only `frame_count` says how many of the
// window's outputs are written: the seek, the duration and the sampling rate
// always come from all of its timestamps, so a smaller count writes the same
// first frames.
std::string window_frames_output(int width, int height,
                                 const std::vector<std::int64_t>& timestamps_us,
                                 std::size_t frame_count) {
  std::ostringstream output;
  output << window_sampling(timestamps_us) << ",scale=" << width << ':' << height
         << " -frames:v " << frame_count << " -f rawvideo -pix_fmt rgb24 pipe:1";
  return output.str();
}

// The frames a face output holds: every one up to the last examined.
std::size_t written_face_frames(const WindowFaceFrames& faces) {
  return (faces.count - 1) * faces.stride + 1;
}

// Reads a face output with `read`, which fills a buffer or returns false at
// the end, and hands on every stride-th frame.
template <typename Read>
void read_face_frames(const WindowFaceFrames& faces, const Read& read) {
  std::vector<std::uint8_t> rgb(static_cast<std::size_t>(faces.width) *
                                static_cast<std::size_t>(faces.height) * 3);
  for (std::size_t index = 0; index < written_face_frames(faces); ++index) {
    if (!read(rgb)) return;
    if (index % faces.stride == 0) faces.on_frame(rgb);
  }
}

// A window's frames at the face size on `descriptor`, up to the last one faces
// are examined in. ffmpeg repeats a picture where the source has a gap, after
// every filter, so only an output with the window's own sampling repeats the
// same ones. Frames between two strides are therefore written and dropped by
// read_face_frames, never by a filter.
std::string window_face_output(const WindowFaceFrames& faces,
                               const std::vector<std::int64_t>& timestamps_us, int descriptor) {
  std::ostringstream output;
  output << window_sampling(timestamps_us) << ",scale=" << faces.width << ':' << faces.height
         << " -frames:v " << written_face_frames(faces)
         << " -f rawvideo -pix_fmt rgb24 pipe:" << descriptor;
  return output.str();
}

std::string window_decode_command(const std::filesystem::path& source_path,
                                  const std::filesystem::path& ffmpeg_path, int width,
                                  int height, const std::vector<std::int64_t>& timestamps_us,
                                  std::size_t frame_count) {
  return window_input(source_path, ffmpeg_path, timestamps_us) +
         window_frames_output(width, height, timestamps_us, frame_count) + quiet_errors();
}

void require_face_frames(const WindowFaceFrames& faces) {
  if (faces.width <= 0 || faces.height <= 0 || faces.stride == 0 || faces.count == 0 ||
      !faces.on_frame) {
    throw std::invalid_argument("a window's face frames need a size, a stride and a receiver");
  }
}

// Reads the second output of a window's command into `faces` on its own
// thread, so the command never waits for either output.
class FaceFrameReader {
 public:
  FaceFrameReader(detail::TwoOutputCommand& command, const WindowFaceFrames& faces)
      : command_(command), thread_([this, &command, &faces] {
          try {
            read_face_frames(faces, [&command](std::vector<std::uint8_t>& rgb) {
              return command.read_second(rgb.data(), rgb.size());
            });
          } catch (...) {
            error_ = std::current_exception();
          }
          // The command stops writing here instead of waiting for a reader.
          command.close_second();
        }) {}
  ~FaceFrameReader() {
    if (!thread_.joinable()) return;
    // The window gave up first: end the command, or it would wait for a
    // reader of its other output.
    command_.stop();
    thread_.join();
  }
  FaceFrameReader(const FaceFrameReader&) = delete;
  FaceFrameReader& operator=(const FaceFrameReader&) = delete;

  void finish() {
    thread_.join();
    if (error_) std::rethrow_exception(error_);
  }

 private:
  detail::TwoOutputCommand& command_;
  std::exception_ptr error_;
  std::thread thread_;
};

std::vector<Srgb8Pixel> rgb24_pixels(const std::vector<std::uint8_t>& raw) {
  std::vector<Srgb8Pixel> pixels;
  pixels.reserve(raw.size() / 3);
  for (std::size_t byte = 0; byte + 2 < raw.size(); byte += 3) {
    pixels.push_back({raw[byte], raw[byte + 1], raw[byte + 2]});
  }
  return pixels;
}

std::string fallback_frame_id(std::size_t index) {
  std::ostringstream value;
  value << "frame_" << std::setw(6) << std::setfill('0') << index + 1;
  return value.str();
}

// `faces` is null for a window decoded without them; its command is then
// exactly window_decode_command.
DecodedCanonicalFrames decode_window(
    const media::MediaIngestPlan& media_plan,
    const std::filesystem::path& ffmpeg_path,
    int width,
    int height,
    const std::vector<std::int64_t>& timestamps_us,
    const WindowFaceFrames* faces,
    FrameCatalog* frame_catalog,
    const std::string& purpose) {
  DecodedCanonicalFrames result;
  if (timestamps_us.empty()) return result;
  if (width <= 0 || height <= 0) {
    result.skipped_reason = "visual entity frame dimensions are not positive";
    return result;
  }
  if (const std::string problem = cadence_problem(timestamps_us); !problem.empty()) {
    result.skipped_reason = problem;
    return result;
  }
  if (ffmpeg_path.has_parent_path() && !std::filesystem::exists(ffmpeg_path)) {
    result.skipped_reason = "ffmpeg not found at: " + ffmpeg_path.string();
    return result;
  }

  result.decoding_attempted = true;
  result.frames_attempted = static_cast<int>(timestamps_us.size());
  FILE* pipe = nullptr;
  std::optional<detail::TwoOutputCommand> shared;
  std::optional<FaceFrameReader> face_reader;
  if (faces == nullptr) {
    const std::string command =
        window_decode_command(media_plan.source_path, ffmpeg_path, width, height, timestamps_us,
                              timestamps_us.size());
    pipe = open_pipe(command.c_str());
    if (pipe == nullptr) {
      result.skipped_reason =
          std::string("failed to start ffmpeg: ") + std::strerror(errno);
      return result;
    }
  } else {
    try {
      shared.emplace(window_input(media_plan.source_path, ffmpeg_path, timestamps_us) +
                     window_frames_output(width, height, timestamps_us, timestamps_us.size()) +
                     window_face_output(*faces, timestamps_us, detail::kSecondOutputDescriptor) +
                     quiet_errors());
    } catch (const std::runtime_error& error) {
      result.skipped_reason = std::string("failed to start ffmpeg: ") + error.what();
      return result;
    }
    face_reader.emplace(*shared, *faces);
  }

  const std::size_t frame_bytes =
      static_cast<std::size_t>(width) * height * 3;
  std::vector<std::uint8_t> raw(frame_bytes);
  for (std::size_t index = 0; index < timestamps_us.size(); ++index) {
    const bool complete = shared ? shared->read_first(raw.data(), frame_bytes)
                                 : std::fread(raw.data(), 1, frame_bytes, pipe) == frame_bytes;
    if (!complete) {
      result.frames_missed +=
          static_cast<int>(timestamps_us.size() - index);
      break;
    }

    std::string id;
    std::size_t frame_index = index;
    if (frame_catalog != nullptr) {
      id = frame_catalog->register_frame(
          timestamps_us[index], purpose, index == 0);
      if (const auto registered =
              frame_catalog->get_frame_index(timestamps_us[index])) {
        frame_index = *registered;
      }
    } else {
      id = fallback_frame_id(index);
    }
    ColorRasterFrame frame{
        id, timestamps_us[index], width, height, index == 0,
        rgb24_pixels(raw)};
    frame.frame_index = frame_index;
    result.frames.push_back(std::move(frame));
  }

  if (face_reader) face_reader->finish();
  const bool exited_cleanly = shared ? shared->wait() : close_pipe(pipe);
  result.frames_decoded = static_cast<int>(result.frames.size());
  result.decoding_succeeded = exited_cleanly && !result.frames.empty();
  if (!exited_cleanly && result.skipped_reason.empty()) {
    result.skipped_reason = "ffmpeg window decoder exited unsuccessfully";
  }
  return result;
}

}  // namespace

DecodedCanonicalFrames decode_visual_entity_window(
    const media::MediaIngestPlan& media_plan, const std::filesystem::path& ffmpeg_path, int width,
    int height, const std::vector<std::int64_t>& timestamps_us, FrameCatalog* frame_catalog,
    const std::string& purpose) {
  return decode_window(media_plan, ffmpeg_path, width, height, timestamps_us, nullptr,
                       frame_catalog, purpose);
}

DecodedCanonicalFrames decode_visual_entity_window_with_faces(
    const media::MediaIngestPlan& media_plan, const std::filesystem::path& ffmpeg_path, int width,
    int height, const std::vector<std::int64_t>& timestamps_us, const WindowFaceFrames& faces,
    FrameCatalog* frame_catalog, const std::string& purpose) {
  require_face_frames(faces);
  return decode_window(media_plan, ffmpeg_path, width, height, timestamps_us, &faces,
                       frame_catalog, purpose);
}

void decode_window_face_frames(const std::filesystem::path& source_path,
                               const std::filesystem::path& ffmpeg_path,
                               const std::vector<std::int64_t>& timestamps_us,
                               const WindowFaceFrames& faces) {
  require_face_frames(faces);
  if (timestamps_us.empty() || !cadence_problem(timestamps_us).empty() ||
      (ffmpeg_path.has_parent_path() && !std::filesystem::exists(ffmpeg_path))) {
    return;
  }
  const std::string command = window_input(source_path, ffmpeg_path, timestamps_us) +
                              window_face_output(faces, timestamps_us, 1) + quiet_errors();
  FILE* pipe = open_pipe(command.c_str());
  if (pipe == nullptr) return;
  std::exception_ptr error;
  try {
    read_face_frames(faces, [pipe](std::vector<std::uint8_t>& rgb) {
      return std::fread(rgb.data(), 1, rgb.size(), pipe) == rgb.size();
    });
  } catch (...) {
    error = std::current_exception();
  }
  (void)close_pipe(pipe);
  if (error) std::rethrow_exception(error);
}

std::vector<ColorRasterFrame> decode_visual_entity_window_outputs(
    const std::filesystem::path& source_path, const std::filesystem::path& ffmpeg_path,
    int width, int height, const std::vector<std::int64_t>& timestamps_us,
    std::span<const std::size_t> output_ordinals) {
  std::vector<ColorRasterFrame> frames;
  if (timestamps_us.empty() || output_ordinals.empty() || width <= 0 || height <= 0 ||
      !cadence_problem(timestamps_us).empty() ||
      (ffmpeg_path.has_parent_path() && !std::filesystem::exists(ffmpeg_path))) {
    return frames;
  }
  const std::size_t frame_count = std::min(timestamps_us.size(), output_ordinals.back() + 1);
  const std::string command = window_decode_command(source_path, ffmpeg_path, width, height,
                                                    timestamps_us, frame_count);
  FILE* pipe = open_pipe(command.c_str());
  if (pipe == nullptr) return frames;
  std::vector<std::uint8_t> raw(static_cast<std::size_t>(width) * height * 3);
  for (std::size_t index = 0; index < frame_count; ++index) {
    if (std::fread(raw.data(), 1, raw.size(), pipe) != raw.size()) break;
    if (index != output_ordinals[frames.size()]) continue;
    frames.push_back({fallback_frame_id(index), timestamps_us[index], width, height, index == 0,
                      rgb24_pixels(raw)});
  }
  (void)close_pipe(pipe);
  return frames;
}

}  // namespace svp::vision
