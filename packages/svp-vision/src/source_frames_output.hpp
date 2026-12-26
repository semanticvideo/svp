#pragma once

// Two extra outputs of an ffmpeg command that name the source frame behind
// every picture it writes (source_frame_id.hpp).
//
// ffmpeg works on shifted times: it takes off the seek and the container's
// start, and in formats whose clock may jump it also corrects the start and
// every jump it finds. So the command writes the decoder's time of every
// picture, which ffmpeg carries through its filters and repeats for a
// repeated picture, and a log with the time of every packet before and after
// the shift. The two together give the time the source states. Asking for
// them changes no picture.

#include "multi_output_command.hpp"
#include "svp/vision/source_frame_id.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace svp::vision::detail {

// Where a command writes the two.
struct SourceFramesOutputs {
  std::size_t pictures = 0;
  std::size_t packets = 0;
};

// Options that stand before the command's input, in place of its log level.
[[nodiscard]] std::string source_frames_input_options();
// Options of the output whose pictures are named.
[[nodiscard]] std::string source_frames_output_options(const SourceFramesOutputs& outputs);
// Ends the command, in place of what it does with its stderr.
[[nodiscard]] std::string source_frames_redirect(const SourceFramesOutputs& outputs);

// The source frame of each picture, in order. An entry is empty when its
// frame has no time, or when the log does not say which one it is.
[[nodiscard]] std::vector<std::optional<SourceFrameId>> parse_source_frames(
    const std::string& pictures, const std::string& packets);

// The source frame the decoder gave first, its time in `timebase`: where
// decoding started, before any frame was dropped to reach the seek. Empty
// when the log does not say.
[[nodiscard]] std::optional<SourceFrameId> first_decoded_frame(const std::string& packets,
                                                               media::Rational timebase);

// Collects both outputs on a thread of its own, so the command never waits
// for a reader of them.
class SourceFramesReader {
 public:
  SourceFramesReader(MultiOutputCommand& command, const SourceFramesOutputs& outputs);
  // Ends the command when finish() was not called.
  ~SourceFramesReader();
  SourceFramesReader(const SourceFramesReader&) = delete;
  SourceFramesReader& operator=(const SourceFramesReader&) = delete;

  // Waits for the end of both.
  [[nodiscard]] std::vector<std::optional<SourceFrameId>> finish();
  // The packet log, once finish() returned.
  [[nodiscard]] const std::string& packets() const { return texts_.at(1); }

 private:
  MultiOutputCommand& command_;
  std::vector<std::string> texts_;
  std::exception_ptr error_;
  std::thread thread_;
};

// The source frame of picture `index`; empty when the command gave none.
[[nodiscard]] std::optional<SourceFrameId> source_frame_at(
    const std::vector<std::optional<SourceFrameId>>& frames, std::size_t index);

}  // namespace svp::vision::detail
