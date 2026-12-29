#include "svp/vision/dense_scan/dense_frame_scan.hpp"

#include "../multi_output_command.hpp"
#include "svp/media/canonical_timing.hpp"
#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/source_frame_id.hpp"

#include <exception>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace svp::vision::dense_scan {
namespace {

// The command's outputs: the colour raster on its stdout, the time of every
// picture, FFmpeg's error log, and the motion raster.
constexpr std::size_t kPixelsOutput = 0;
constexpr std::size_t kTimesOutput = 1;
constexpr std::size_t kLogOutput = 2;
constexpr std::size_t kMotionOutput = 3;
constexpr std::size_t kOutputs = 4;

// What FFmpeg writes for a picture without a time and for one it knows no
// frame of (source_frames_output.cpp reads the same values).
constexpr std::int64_t kNoPts = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kNoFrame = std::numeric_limits<std::int64_t>::max();

constexpr std::int64_t kMicrosecondsPerSecond = 1'000'000;

// How much of FFmpeg's error log a failed scan reports: its first complaints
// name the problem; a damaged stream can repeat one for every packet.
constexpr std::size_t kLogExcerptBytes = 2000;

std::string shell_quote(const std::string& text) {
  std::string quoted = "'";
  for (const char c : text) {
    quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
  }
  return quoted + "'";
}

// -copyts keeps the source's own timestamps, so the time FFmpeg writes for a
// picture (ptsi, in the stream timebase tbi) is the presentation time the
// source states for its frame. -fps_mode passthrough hands on every decoded
// frame once, without dropping or repeating any to reach a constant rate.
// Each decoded frame is split and scaled to both rasters, so the two outputs
// carry the same frames in the same order.
std::string scan_command(const media::MediaIngestPlan& plan,
                         const std::filesystem::path& ffmpeg_path) {
  std::ostringstream graph;
  graph << "[0:" << plan.primary_video_stream.index << "]split=2[colour_in][motion_in];"
        << "[colour_in]scale=" << kRasterWidth << ":" << kRasterHeight
        << ":flags=" << kScaleAlgorithm << "[colour];"
        << "[motion_in]scale=" << kMotionRasterWidth << ":" << kMotionRasterHeight
        << ":flags=" << kScaleAlgorithm << "[motion]";
  std::ostringstream command;
  command << shell_quote(ffmpeg_path.string()) << " -hide_banner -nostats -v error -copyts"
          << " -i " << shell_quote(plan.source_path.string()) << " -filter_complex "
          << shell_quote(graph.str()) << " -map '[colour]' -fps_mode passthrough"
          << " -stats_enc_pre:v pipe:" << detail::output_descriptor(kTimesOutput)
          << " -stats_enc_pre_fmt:v '{ptsi} {tbi}'"
          << " -f rawvideo -pix_fmt " << kPixelFormat << " pipe:1"
          << " -map '[motion]' -fps_mode passthrough -f rawvideo -pix_fmt " << kMotionPixelFormat
          << " pipe:" << detail::output_descriptor(kMotionOutput) << " 2>&"
          << detail::output_descriptor(kLogOutput);
  return command.str();
}

// The presentation time of each picture, from FFmpeg's "<ptsi> <num>/<den>"
// lines. A picture whose line is missing or names no time has none.
std::vector<std::optional<std::int64_t>> picture_times(const std::string& lines,
                                                       std::size_t pictures,
                                                       const media::VideoStreamProbe& stream) {
  std::vector<std::optional<std::int64_t>> times(pictures);
  std::istringstream input(lines);
  std::size_t index = 0;
  for (std::string line; index < pictures && std::getline(input, line); ++index) {
    std::istringstream fields(line);
    std::int64_t pts = 0;
    media::Rational timebase;
    char slash = '\0';
    // A line of another form would shift every later picture.
    if (!(fields >> pts >> timebase.numerator >> slash >> timebase.denominator) || slash != '/') {
      break;
    }
    if (pts == kNoPts || pts == kNoFrame) continue;
    const std::optional<SourceFrameTime> time = source_frame_time(
        SourceFrameId{.stream_index = stream.index, .pts = pts, .timebase = timebase}, stream);
    if (time) times[index] = time->pts_us;
  }
  return times;
}


// Collects the time and log outputs on a thread of their own, so the command
// never waits for a reader of them while the pixels are read.
class TextOutputs {
 public:
  explicit TextOutputs(detail::MultiOutputCommand& command)
      : command_(command), thread_([this] {
          try {
            texts_ = command_.read_all({kTimesOutput, kLogOutput});
          } catch (...) {
            error_ = std::current_exception();
          }
          command_.close(kTimesOutput);
          command_.close(kLogOutput);
        }) {}
  ~TextOutputs() {
    if (!thread_.joinable()) return;
    command_.stop();
    thread_.join();
  }
  TextOutputs(const TextOutputs&) = delete;
  TextOutputs& operator=(const TextOutputs&) = delete;

  // Times first, then the log.
  [[nodiscard]] std::vector<std::string> finish() {
    thread_.join();
    if (error_) std::rethrow_exception(error_);
    return texts_;
  }

 private:
  detail::MultiOutputCommand& command_;
  std::vector<std::string> texts_;
  std::exception_ptr error_;
  std::thread thread_;
};

}  // namespace

std::optional<std::int64_t> nominal_frame_duration_us(const media::VideoStreamProbe& stream) {
  const std::optional<media::Rational> rate = stream.timing.average_frame_rate;
  if (!rate || rate->numerator <= 0 || rate->denominator <= 0 ||
      rate->denominator > std::numeric_limits<std::int64_t>::max() / kMicrosecondsPerSecond) {
    return std::nullopt;
  }
  const std::int64_t duration =
      media::round_half_to_even(rate->denominator * kMicrosecondsPerSecond, rate->numerator);
  if (duration <= 0) return std::nullopt;
  return duration;
}

DenseScanResult scan_every_frame(const media::MediaIngestPlan& plan,
                                 const std::filesystem::path& ffmpeg_path,
                                 const DenseFrameVisitor& visit) {
  DenseScanResult result;
  result.nominal_frame_duration_us = nominal_frame_duration_us(plan.primary_video_stream);

  detail::MultiOutputCommand command(scan_command(plan, ffmpeg_path), kOutputs);
  std::vector<std::string> texts;
  int exit_code = 0;
  {
    TextOutputs text_outputs(command);
    std::vector<std::uint8_t> pixels(kFrameBytes);
    std::vector<std::uint8_t> motion(kMotionFrameBytes);
    // The two rasters are read in step: FFmpeg writes each frame to both, so
    // neither output runs more than its pipe's buffer ahead of the other. A
    // visitor that throws leaves through the destructors, which stop the
    // command and collect it.
    while (command.read(kPixelsOutput, pixels.data(), pixels.size()) == pixels.size() &&
           command.read(kMotionOutput, motion.data(), motion.size()) == motion.size()) {
      visit(DenseScanFrame{.index = result.frames_decoded, .rgb = pixels, .motion = motion});
      ++result.frames_decoded;
    }
    texts = text_outputs.finish();
    exit_code = command.wait();
  }

  if (exit_code != 0) {
    const std::string log = texts.at(1).substr(0, kLogExcerptBytes);
    if (result.frames_decoded == 0) {
      throw std::runtime_error("the dense scan decoded no frame (ffmpeg exit " +
                               std::to_string(exit_code) + "): " + log);
    }
    result.status = DenseScanStatus::partial;
    result.error = "ffmpeg exit " + std::to_string(exit_code) + ": " + log;
  } else if (result.frames_decoded == 0) {
    throw std::runtime_error("the dense scan found no frame in the primary video stream");
  }
  result.frame_pts_us =
      picture_times(texts.at(0), result.frames_decoded, plan.primary_video_stream);
  return result;
}

}  // namespace svp::vision::dense_scan
