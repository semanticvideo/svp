#include "decoder_times_output.hpp"

#include <limits>
#include <sstream>

namespace svp::vision::detail {
namespace {

// What ffmpeg writes for a frame without a time.
constexpr std::int64_t kNoDecoderPts = std::numeric_limits<std::int64_t>::max();

}  // namespace

std::string decoder_times_option(int descriptor) {
  // ptsi and tbi are the decoded frame's time and its timebase, before any
  // filter.
  return " -stats_enc_pre:v pipe:" + std::to_string(descriptor) +
         " -stats_enc_pre_fmt:v '{ptsi} {tbi}'";
}

std::vector<std::optional<DecoderFrameTime>> parse_decoder_times(const std::string& text,
                                                                 std::int64_t seek_us) {
  std::vector<std::optional<DecoderFrameTime>> times;
  std::istringstream lines(text);
  std::string line;
  while (std::getline(lines, line)) {
    std::istringstream fields(line);
    DecoderFrameTime time{.seek_us = seek_us};
    char slash = '\0';
    if (!(fields >> time.pts >> time.timebase.numerator >> slash >> time.timebase.denominator) ||
        slash != '/') {
      break;
    }
    const bool known = time.pts != kNoDecoderPts && time.timebase.numerator > 0 &&
                       time.timebase.denominator > 0;
    times.push_back(known ? std::optional(time) : std::nullopt);
  }
  return times;
}

DecoderTimesReader::DecoderTimesReader(MultiOutputCommand& command, std::size_t output,
                                       std::int64_t seek_us)
    : command_(command), seek_us_(seek_us), thread_([this, output] {
        try {
          text_ = command_.read_all(output);
        } catch (...) {
          error_ = std::current_exception();
        }
        command_.close(output);
      }) {}

DecoderTimesReader::~DecoderTimesReader() {
  if (!thread_.joinable()) return;
  command_.stop();
  thread_.join();
}

std::vector<std::optional<DecoderFrameTime>> DecoderTimesReader::finish() {
  thread_.join();
  if (error_) std::rethrow_exception(error_);
  return parse_decoder_times(text_, seek_us_);
}

std::optional<DecoderFrameTime> decoder_time_at(
    const std::vector<std::optional<DecoderFrameTime>>& times, std::size_t index) {
  return index < times.size() ? times[index] : std::nullopt;
}

}  // namespace svp::vision::detail
