// The arithmetic and the text between ffmpeg's decoder clock and a source
// frame's own time (decoder_frame_time.hpp, decoder_times_output.hpp), and
// how the frame catalog keeps it.

#include "decoder_times_output.hpp"
#include "svp/vision/decoder_frame_time.hpp"
#include "svp/vision/frame_catalog.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace svp::vision;
using svp::media::Rational;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

struct Source {
  svp::media::MediaProbe probe;
  svp::media::VideoStreamProbe stream;

  [[nodiscard]] std::optional<SourceFrameTime> time(const DecoderFrameTime& decoder) const {
    return source_frame_time(decoder, probe, stream);
  }
};

Source source(Rational timebase, std::int64_t stream_start_pts,
              std::optional<std::int64_t> container_start_us) {
  Source result;
  result.probe.container_start_us = container_start_us;
  result.stream.timing.timebase = timebase;
  result.stream.timing.start_pts = stream_start_pts;
  return result;
}

void the_shift_is_undone_exactly() {
  const Rational tick{1, 30000};
  // The stream starts 0.1 s after the container does.
  const auto clip = source(tick, 33000, 1'000'000);
  const auto time = clip.time({.pts = 1001, .timebase = tick, .seek_us = 3'000'000});
  require(time && time->pts == 121'001, "the seek and the container's start are added back");
  // (121001 - 33000) / 30000 s.
  require(time->pts_us == 2'933'367, "and the time counts from the stream's start");

  // A shift of half a tick goes away from zero, as ffmpeg's does.
  const Rational millisecond{1, 1000};
  const auto rounded = source(millisecond, 0, std::nullopt);
  require(rounded.time({.pts = 0, .timebase = millisecond, .seek_us = 1'500})->pts == 2,
          "half a tick rounds up");
  require(rounded.time({.pts = 0, .timebase = millisecond, .seek_us = 1'499})->pts == 1,
          "less rounds down");
  const auto early = source(millisecond, -10, -4'500);
  require(early.time({.pts = 0, .timebase = millisecond, .seek_us = 0})->pts == -5,
          "half a tick before zero rounds down");
}

void an_unknown_time_is_not_guessed() {
  const Rational tick{1, 30000};
  const auto clip = source(tick, 3000, 0);
  require(!clip.time({.pts = 5000, .timebase = {1, 90000}, .seek_us = 0}),
          "another timebase is another stream");
  require(clip.time({.pts = 5000, .timebase = {2, 60000}, .seek_us = 0}).has_value(),
          "an unreduced timebase is the same one");
  require(!clip.time({.pts = 2999, .timebase = tick, .seek_us = 0}),
          "a frame before the stream's start has no time from it");
  require(clip.time({.pts = 3000, .timebase = tick, .seek_us = 0})->pts_us == 0,
          "the first frame is at zero");
}

void ffmpegs_lines_are_read() {
  const std::string none = std::to_string(std::numeric_limits<std::int64_t>::max());
  const auto times = detail::parse_decoder_times("-5 1/600\n" + none + " 1/600\n20 1/600\n", 7);
  require(times.size() == 3 && times[0] == DecoderFrameTime{-5, {1, 600}, 7} && !times[1] &&
              times[2] == DecoderFrameTime{20, {1, 600}, 7},
          "one entry per line, empty for a frame without a time");
  require(detail::parse_decoder_times("", 0).empty(), "no line is no time");
  require(detail::parse_decoder_times("3 1/600\nnoise\n4 1/600\n", 0).size() == 1,
          "a line that is no time ends the list, so no later one moves up");
  require(!detail::decoder_time_at(times, 3), "a picture beyond the list has no time");
}

void the_json_form_is_strict() {
  const DecoderFrameTime time{.pts = -7, .timebase = {1001, 30000}, .seek_us = 12};
  require(decoder_frame_time_from_json(decoder_frame_time_to_json(time)) == time, "a time returns");
  require(!decoder_frame_time_from_json(decoder_frame_time_to_json(std::nullopt)),
          "and so does none");
  for (const char* text : {"[1,2,3]", "[1,2,3,4.5]", "{}", "5", R"(["1",2,3,4])"}) {
    bool refused = false;
    try {
      (void)decoder_frame_time_from_json(nlohmann::json::parse(text));
    } catch (const std::invalid_argument&) {
      refused = true;
    }
    require(refused, std::string("refused: ") + text);
  }
}

void the_catalog_keeps_every_source_frame() {
  constexpr std::int64_t kSampleUs = 1'000;
  const DecoderFrameTime window{.pts = 1, .timebase = {1, 30}, .seek_us = 0};
  const DecoderFrameTime seek{.pts = 2, .timebase = {1, 30}, .seek_us = kSampleUs};
  for (const bool planned : {false, true}) {
    FrameCatalog catalog;
    if (planned) {
      catalog.register_frame(kSampleUs, kOcrFramePurpose);
      catalog.lock_to_plan();
    }
    catalog.register_frame(kSampleUs, kVisualEntityTrackingFramePurpose, true, window);
    catalog.register_frame(kSampleUs, kOcrFramePurpose, false, seek);
    catalog.register_frame(kSampleUs, kOcrFramePurpose, false, seek);
    catalog.register_frame(kSampleUs, kColorFramePurpose);
    const auto entries = catalog.entries();
    require(entries.size() == 1 &&
                entries.front().sources ==
                    std::set<FrameSource>{{kVisualEntityTrackingFramePurpose, window},
                                          {kOcrFramePurpose, seek}},
            "one sampling time keeps the frame of each stage once");
  }
}

}  // namespace

int main() {
  try {
    the_shift_is_undone_exactly();
    an_unknown_time_is_not_guessed();
    ffmpegs_lines_are_read();
    the_json_form_is_strict();
    the_catalog_keeps_every_source_frame();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All decoder frame time tests passed.\n";
  return 0;
}
