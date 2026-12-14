#include "svp/vision/evidence_crop_work.hpp"

#include "measurement_cpu.hpp"
#include "svp/progress/measurement_log.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string_view>
#include <sys/wait.h>

namespace svp::vision {
namespace {

struct CropProcessMeasurement {
  using Clock = std::chrono::steady_clock;

  const char* phase;
  const std::string& command;
  std::int64_t seek_us;
  bool enabled = svp::progress::measurement_enabled();
  std::int64_t wall_us = enabled ? svp::progress::measurement_wall_us() : 0;
  std::int64_t caller_cpu = enabled ? measurement::caller_cpu_us() : -1;
  Clock::time_point launched = enabled ? Clock::now() : Clock::time_point{};
  Clock::time_point pipe_opened = launched;
  Clock::time_point pipe_read = launched;
  Clock::time_point reaped = launched;

  void mark(Clock::time_point& point) const {
    if (enabled) point = Clock::now();
  }

  void report(std::size_t bytes, int status) const {
    if (!enabled) return;
    const auto to_us = [](auto duration) {
      return std::chrono::duration_cast<std::chrono::microseconds>(duration).count();
    };
    const auto done = Clock::now();
    const auto caller_end = measurement::caller_cpu_us();
    svp::progress::measurement_log("crop_process", nlohmann::json{
        {"phase", phase}, {"wall_us", wall_us}, {"seek_us", seek_us},
        {"spawn_us", to_us(pipe_opened - launched)},
        {"pipe_us", to_us(pipe_read - pipe_opened)},
        {"reap_us", to_us(reaped - pipe_read)},
        {"post_us", to_us(done - reaped)},
        {"caller_cpu_us", caller_cpu >= 0 && caller_end >= caller_cpu ? caller_end - caller_cpu : -1},
        {"pipe_bytes", bytes}, {"status", status}, {"command", command}
    }.dump());
  }
};

std::string shell_quote(const std::string& text) {
  std::string quoted = "'";
  for (const char c : text) {
    if (c == '\'') {
      quoted += "'\\''";
    } else {
      quoted += c;
    }
  }
  quoted += "'";
  return quoted;
}

std::string shell_quote(const std::filesystem::path& path) {
  return shell_quote(path.string());
}

std::string trim(const std::string& s) {
  std::size_t start = s.find_first_not_of(" \t\r\n");
  if (start == std::string::npos) return "";
  std::size_t end = s.find_last_not_of(" \t\r\n");
  return s.substr(start, end - start + 1);
}

std::string microseconds_to_seek_string(std::int64_t us) {
  const std::int64_t seconds = us / 1000000;
  const std::int64_t fraction = us % 1000000;
  std::ostringstream oss;
  oss << seconds << "." << std::setw(6) << std::setfill('0') << fraction;
  return oss.str();
}

// Crops narrower than kMinOcrCropWidth are upscaled 2x (at most to
// kMaxCropWidth) so the recognizer sees readable glyphs; wider ones are
// scaled down to kMaxCropWidth. The evidence-crop stage has always encoded
// crops this way; the values are part of the crop bytes every build writes.
constexpr int kMinOcrCropWidth = 500;
constexpr int kMaxCropWidth = 2000;
// Each batch lane owns one decode at a time. Limit FFmpeg's decoder, filter
// and encoder pools so its subprocess does not create more compute lanes.
constexpr std::string_view kSingleCodecThread = " -threads 1";
constexpr std::string_view kSingleFilterThread = " -filter_threads 1";

struct ScaledCropSize {
  int width = 0;
  int height = 0;
  bool scaled = false;
};

ScaledCropSize scaled_crop_size(int target_width, int target_height) {
  if (target_width < kMinOcrCropWidth) {
    const int scaled_width = std::min(target_width * 2, kMaxCropWidth);
    const int scaled_height = static_cast<int>(
        std::round(static_cast<double>(target_height) * scaled_width /
                   std::max(1, target_width)));
    return {scaled_width, scaled_height, true};
  }
  if (target_width > kMaxCropWidth) {
    const int scaled_width = kMaxCropWidth;
    const int scaled_height = static_cast<int>(
        std::round(static_cast<double>(target_height) * scaled_width /
                   std::max(1, target_width)));
    return {scaled_width, scaled_height, true};
  }
  return {target_width, target_height, false};
}

std::string crop_output_args(const EvidenceCropJob& job,
                             const std::filesystem::path& output_path, bool limit_threads) {
  std::string crop_filter =
      "crop=" + std::to_string(job.width) + ":" +
      std::to_string(job.height) + ":" +
      std::to_string(job.left) + ":" +
      std::to_string(job.top);

  if (const ScaledCropSize scaled = scaled_crop_size(job.width, job.height);
      scaled.scaled) {
    crop_filter += ",scale=" + std::to_string(scaled.width) + ":" +
                    std::to_string(scaled.height);
  }

  std::string codec_opts;
  if (job.image_format == "jpeg" || job.image_format == "jpg") {
    codec_opts = " -c:v mjpeg -q:v " + std::to_string(
        std::max(1, std::min(31, 31 - (job.jpeg_quality * 31) / 100)));
    crop_filter += ",format=yuvj420p";
  }

  return " -vf " + shell_quote(crop_filter) + " -vframes 1" +
         codec_opts + (limit_threads ? std::string(kSingleCodecThread) : "") +
         " -y " + shell_quote(output_path);
}

bool run_crop_extract(const std::filesystem::path& ffmpeg_path,
                      const std::filesystem::path& source_path,
                      std::span<const EvidenceCropImageOutput> outputs,
                      const char* phase, std::string& error, bool limit_threads) {
  const auto seek_us = outputs.front().job.seek_us;
  std::string cmd = shell_quote(ffmpeg_path) + " -v error -ss " +
                    microseconds_to_seek_string(seek_us);
  if (limit_threads) cmd.append(kSingleFilterThread).append(kSingleCodecThread);
  cmd += " -i " + shell_quote(source_path);
  for (const auto& output : outputs) {
    cmd += crop_output_args(output.job, output.path, limit_threads);
  }
  cmd += " 2>&1";

  CropProcessMeasurement timing{phase, cmd, seek_us};
  FILE* pipe = popen(cmd.c_str(), "r");
  timing.mark(timing.pipe_opened);
  if (!pipe) {
    error = "popen failed: " + std::string(std::strerror(errno));
    return false;
  }

  std::string output;
  char buffer[4096];
  while (true) {
    const std::size_t n = fread(buffer, 1, sizeof(buffer), pipe);
    if (n == 0) break;
    output.append(buffer, n);
  }
  timing.mark(timing.pipe_read);
  const int status = pclose(pipe);
  timing.mark(timing.reaped);
  const bool ok = WIFEXITED(status) && WEXITSTATUS(status) == 0 &&
      std::all_of(outputs.begin(), outputs.end(), [](const auto& output) {
        return std::filesystem::exists(output.path);
      });

  if (!ok) {
    error = trim(output);
    if (error.empty()) {
      error = "ffmpeg exited with status " +
              std::to_string(WIFEXITED(status) ? WEXITSTATUS(status) : status);
    }
  }
  timing.report(output.size(), status);
  return ok;
}

}  // namespace

std::uint64_t evidence_crop_image_pixels(const EvidenceCropJob& job) {
  const ScaledCropSize size = scaled_crop_size(job.width, job.height);
  return static_cast<std::uint64_t>(std::max(0, size.width)) *
         static_cast<std::uint64_t>(std::max(0, size.height));
}

bool extract_evidence_crop_image(const std::filesystem::path& ffmpeg_path,
                                 const std::filesystem::path& source_path,
                                 const EvidenceCropJob& job,
                                 const std::filesystem::path& output_path,
                                 std::string& error, bool limit_threads) {
  const EvidenceCropImageOutput output{job, output_path};
  return run_crop_extract(ffmpeg_path, source_path, std::span(&output, 1), "extract", error,
                          limit_threads);
}

bool extract_evidence_crop_images(const std::filesystem::path& ffmpeg_path,
                                  const std::filesystem::path& source_path,
                                  std::span<const EvidenceCropImageOutput> outputs, bool limit_threads) {
  if (outputs.empty() ||
      !std::all_of(outputs.begin(), outputs.end(), [&](const auto& output) {
        return output.job.seek_us == outputs.front().job.seek_us;
      })) {
    return false;
  }
  // Each JPEG keeps the same independent filter chain, encoder and muxer.
  // The input and automatic video selection are shared at the original seek.
  std::string error;
  return run_crop_extract(ffmpeg_path, source_path, outputs, "extract_shared_seek", error,
                          limit_threads);
}

std::optional<ColorRasterFrame> decode_evidence_crop_image(
    const std::filesystem::path& ffmpeg_path,
    const std::filesystem::path& image_path,
    int width,
    int height,
    const std::string& frame_id,
    std::int64_t timestamp_us,
    bool limit_threads) {
  if (width <= 0 || height <= 0 || !std::filesystem::exists(image_path)) {
    return std::nullopt;
  }

  std::string cmd = shell_quote(ffmpeg_path) + " -v error";
  if (limit_threads) cmd.append(kSingleFilterThread).append(kSingleCodecThread);
  cmd += " -i " + shell_quote(image_path) +
      " -vf scale=" + std::to_string(width) + ":" + std::to_string(height) +
      " -vframes 1"
      " -f rawvideo"
      " -pix_fmt rgb24";
  if (limit_threads) cmd.append(kSingleCodecThread);
  cmd += " pipe:1 2>/dev/null";

  CropProcessMeasurement timing{"roi_decode", cmd, timestamp_us};
  FILE* pipe = popen(cmd.c_str(), "r");
  timing.mark(timing.pipe_opened);
  if (pipe == nullptr) return std::nullopt;

  const std::size_t expected_bytes =
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3;
  std::vector<std::uint8_t> raw_bytes(expected_bytes);
  const std::size_t bytes_read = std::fread(raw_bytes.data(), 1, expected_bytes, pipe);
  timing.mark(timing.pipe_read);
  const int status = pclose(pipe);
  timing.mark(timing.reaped);

  if (bytes_read != expected_bytes ||
      !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    timing.report(bytes_read, status);
    return std::nullopt;
  }

  ColorRasterFrame frame;
  frame.frame_id = frame_id;
  frame.frame_index = 0;
  frame.timestamp_us = timestamp_us;
  frame.width = width;
  frame.height = height;
  frame.keyframe = false;
  frame.pixels.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
  for (std::size_t i = 0; i < raw_bytes.size(); i += 3) {
    frame.pixels.push_back({raw_bytes[i], raw_bytes[i + 1], raw_bytes[i + 2]});
  }
  timing.report(bytes_read, status);
  return frame;
}

EvidenceCropRoi reread_evidence_crop(const PpOcrSession& session,
                                     const PpOcrOptions& options,
                                     const std::optional<ColorRasterFrame>& crop) {
  EvidenceCropRoi roi;
  if (!crop.has_value()) {
    return roi;
  }
  roi.decoded = true;
  using Clock = std::chrono::steady_clock;
  const bool measure = svp::progress::measurement_enabled();
  const auto started = measure ? Clock::now() : Clock::time_point{};
  const auto cpu_started = measure ? measurement::caller_cpu_us() : -1;
  const PpOcrDetection detection = run_pp_ocr_recognition_on_crop(session, options, *crop);
  if (measure) {
    const auto cpu_finished = measurement::caller_cpu_us();
    const auto elapsed = Clock::now() - started;
    svp::progress::measurement_log("crop_roi_inference", nlohmann::json{
        {"seek_us", crop->timestamp_us}, {"wall_us", svp::progress::measurement_wall_us()},
        {"elapsed_us", std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()},
        {"caller_cpu_us", cpu_started >= 0 && cpu_finished >= cpu_started ? cpu_finished - cpu_started : -1},
    }.dump());
  }
  roi.text = detection.text;
  roi.score = detection.score;
  return roi;
}

}  // namespace svp::vision
