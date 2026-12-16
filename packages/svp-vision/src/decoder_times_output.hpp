#pragma once

// An extra output of an ffmpeg command: the decoder's time of the source
// frame behind every picture the command writes (decoder_frame_time.hpp).
// ffmpeg carries that time with the picture through its filters and repeats
// it for a repeated picture. Asking for it changes no picture.

#include "multi_output_command.hpp"
#include "svp/vision/decoder_frame_time.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace svp::vision::detail {

// Output options that write the times of the output they stand before to
// `descriptor`.
[[nodiscard]] std::string decoder_times_option(int descriptor);

// What the command wrote there, one entry per picture in order. An entry is
// empty when the decoder had no time for its frame. Reading stops at a line
// that is not a time.
[[nodiscard]] std::vector<std::optional<DecoderFrameTime>> parse_decoder_times(
    const std::string& text, std::int64_t seek_us);

// Collects a command's times on its own thread, so the command never waits
// for a reader of them.
class DecoderTimesReader {
 public:
  DecoderTimesReader(MultiOutputCommand& command, std::size_t output, std::int64_t seek_us);
  // Ends the command when finish() was not called.
  ~DecoderTimesReader();
  DecoderTimesReader(const DecoderTimesReader&) = delete;
  DecoderTimesReader& operator=(const DecoderTimesReader&) = delete;

  // Waits for the end of the output.
  [[nodiscard]] std::vector<std::optional<DecoderFrameTime>> finish();

 private:
  MultiOutputCommand& command_;
  std::int64_t seek_us_;
  std::string text_;
  std::exception_ptr error_;
  std::thread thread_;
};

// The time of picture `index`; empty when the command gave none.
[[nodiscard]] std::optional<DecoderFrameTime> decoder_time_at(
    const std::vector<std::optional<DecoderFrameTime>>& times, std::size_t index);

}  // namespace svp::vision::detail
