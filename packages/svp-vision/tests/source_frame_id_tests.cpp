// How ffmpeg's output names the source frame behind a picture
// (source_frames_output.hpp), what its time is (source_frame_id.hpp), and how
// the frame catalog keeps it.

#include "source_frames_output.hpp"
#include "svp/vision/source_frame_id.hpp"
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

constexpr Rational kTick{1, 90000};

svp::media::VideoStreamProbe stream(std::int32_t index, std::int64_t start_pts) {
  svp::media::VideoStreamProbe result;
  result.index = index;
  result.timing.timebase = kTick;
  result.timing.start_pts = start_pts;
  return result;
}

void a_frame_has_the_time_of_its_stream() {
  const auto video = stream(1, 9000);
  const SourceFrameId frame{.stream_index = 1, .pts = 9001, .timebase = kTick};
  const auto time = source_frame_time(frame, video);
  // 1 / 90000 s.
  require(time && time->pts == 9001 && time->pts_us == 11, "it counts from the stream's start");
  require(source_frame_time({.stream_index = 1, .pts = 9000, .timebase = {2, 180000}}, video)
                  ->pts_us == 0,
          "an unreduced timebase is the same one");
  require(!source_frame_time({.stream_index = 0, .pts = 9001, .timebase = kTick}, video),
          "another stream's frame has no time in this one");
  require(!source_frame_time({.stream_index = 1, .pts = 9001, .timebase = {1, 30000}}, video),
          "nor has one with another timebase");
  require(!source_frame_time({.stream_index = 1, .pts = 8999, .timebase = kTick}, video),
          "nor one before the stream's start");
}

std::string time_text(std::optional<std::int64_t> value) {
  return value ? std::to_string(*value) : "NOPTS";
}

struct LoggedPacket {
  std::optional<std::int64_t> pts;
  std::optional<std::int64_t> dts;
  std::optional<std::int64_t> shifted_pts;
  std::optional<std::int64_t> shifted_dts;
};

// The two lines ffmpeg logs for a packet, with a third it writes in between.
std::string logged(const LoggedPacket& packet, int stream_index = 2,
                   const std::string& type = "video") {
  const auto line = [&](const std::string& step, const auto& pts, const auto& dts) {
    return "[vist#0:2/codec @ 0x1] " + step + " -> ist_index:0:" + std::to_string(stream_index) +
           " type:" + type + " pkt_pts:" + time_text(pts) + " pkt_pts_time:9.9 pkt_dts:" +
           time_text(dts) + " pkt_dts_time:9.9 duration:1 duration_time:0.1\n";
  };
  return line("demuxer", packet.pts, packet.dts) +
         line("demuxer+tsfixup", packet.shifted_pts, packet.shifted_dts) +
         line("demuxer+ffmpeg", packet.shifted_pts, packet.shifted_dts);
}

std::optional<SourceFrameId> only_frame(const std::string& pictures, const std::string& packets) {
  const auto frames = detail::parse_source_frames(pictures, packets);
  require(frames.size() == 1, "one picture has one entry");
  return frames.front();
}

void the_log_undoes_every_shift() {
  const std::string log = "Input #0\n" + logged({1000, 900, 100, 0}) +
                          logged({1100, 1000, 200, 100}) + "Stream mapping:\n";
  const auto frames = detail::parse_source_frames("100 1/90000\n200 1/90000\n200 1/90000\n", log);
  const SourceFrameId second{.stream_index = 2, .pts = 1100, .timebase = kTick};
  require(frames.size() == 3 && frames[0]->pts == 1000 && frames[1] == second &&
              frames[2] == second,
          "each picture has its source frame, a repeated one the same");
  require(!detail::source_frame_at(frames, 3), "a picture beyond the list has none");

  // Packets without a pts of their own, as in AVI.
  const std::string dts_only = logged({std::nullopt, 900, std::nullopt, 0});
  require(only_frame("40 1/90000\n", dts_only)->pts == 940, "one shift holds for every frame");
}

void a_jump_is_resolved_by_the_frames_own_packet() {
  const std::string jump = logged({1000, 1000, 0, 0}) + logged({90'000, 90'000, 100, 100});
  require(only_frame("0 1/90000\n", jump)->pts == 1000 &&
              only_frame("100 1/90000\n", jump)->pts == 90'000,
          "each side of the jump has its own time");
  require(!only_frame("50 1/90000\n", jump), "a time no packet had is not guessed");
  require(!only_frame("100 1/90000\n", jump + logged({200, 200, 100, 100})),
          "nor is one two packets had");
}

void only_ffmpegs_own_lines_count() {
  const std::string log = logged({1000, 900, 100, 0});
  // A title that holds the lines of a packet of another stream.
  std::string title = "    title           : " + logged({7, 7, 3, 3}, 1);
  title.insert(title.find('\n') + 1, "                    : ");
  title.insert(title.rfind('\n', title.size() - 2) + 1, "                    : ");
  require(only_frame("100 1/90000\n", title + log)->pts == 1000, "metadata is no packet");

  // Without the stream's name, and with colours around it.
  const std::string name = "[vist#0:2/codec @ 0x1] ";
  for (const std::string& written :
       {std::string(), "\x1b[48;5;0m\x1b[38;5;147m" + name + "\x1b[0m\x1b[0m"}) {
    std::string lines = log;
    for (std::size_t at = 0; (at = lines.find(name, at)) != std::string::npos;) {
      lines.replace(at, name.size(), written);
      at += written.size();
    }
    require(only_frame("100 1/90000\n", lines)->pts == 1000, "the line is ffmpeg's own");
  }
}

void what_the_log_does_not_say_is_unknown() {
  const std::string log = logged({1000, 900, 100, 0});
  using Pts = std::numeric_limits<std::int64_t>;
  for (const std::int64_t none : {Pts::min(), Pts::max()}) {
    require(!only_frame(std::to_string(none) + " 1/90000\n", log), "a frame without a time");
  }
  require(!only_frame("100 1/90000\n", ""), "a command that logged no packet");
  require(!only_frame("100 1/90000\n", logged({1000, 900, 100, 0}, 1, "audio")),
          "packets that are not video");
  require(!only_frame("100 1/90000\n", log + logged({1000, 900, 100, 0}, 3)),
          "two video streams");
  require(detail::parse_source_frames("", log).empty(), "no line is no picture");
  require(detail::parse_source_frames("100 1/90000\nnoise\n100 1/90000\n", log).size() == 1,
          "a line of another form ends the list, so no later one moves up");
}

void the_json_form_is_strict() {
  const SourceFrameId time{.stream_index = 0, .pts = -7, .timebase = {1001, 30000}};
  require(source_frame_id_from_json(source_frame_id_to_json(time)) == time, "a time returns");
  require(!source_frame_id_from_json(source_frame_id_to_json(std::nullopt)),
          "and so does none");
  for (const char* text : {"[1,2,3]", "[1,2,3,4.5]", "[-1,2,3,4]", "{}", "5", R"(["1",2,3,4])",
                           "[0,18446744073709551615,1,90000]"}) {
    bool refused = false;
    try {
      (void)source_frame_id_from_json(nlohmann::json::parse(text));
    } catch (const std::invalid_argument&) {
      refused = true;
    }
    require(refused, std::string("refused: ") + text);
  }
}

void the_catalog_keeps_every_source_frame() {
  constexpr std::int64_t kSampleUs = 1'000;
  const SourceFrameId window{.stream_index = 0, .pts = 1, .timebase = {1, 30}};
  const SourceFrameId seek{.stream_index = 0, .pts = 2, .timebase = {1, 30}};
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
    a_frame_has_the_time_of_its_stream();
    the_log_undoes_every_shift();
    a_jump_is_resolved_by_the_frames_own_packet();
    only_ffmpegs_own_lines_count();
    what_the_log_does_not_say_is_unknown();
    the_json_form_is_strict();
    the_catalog_keeps_every_source_frame();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All source frame tests passed.\n";
  return 0;
}
