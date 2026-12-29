#include "source_frames_output.hpp"

#include <charconv>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string_view>

namespace svp::vision::detail {
namespace {

// What ffmpeg writes for a picture whose frame has no time, and for one it
// knows no frame of.
constexpr std::int64_t kNoPts = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kNoFrame = std::numeric_limits<std::int64_t>::max();

// How the log names a packet as the demuxer gave it, and the same packet after
// every shift. ffmpeg logs the two one after the other.
constexpr std::string_view kPacketRead = "demuxer -> ist_index:";
constexpr std::string_view kPacketShifted = "demuxer+ffmpeg -> ist_index:";
// How the log names a frame as the decoder gives it, on the shifted clock.
constexpr std::string_view kFrameDecoded = "decoder -> ";
constexpr std::string_view kDecodedPts = "pts:";

// What stands before the text of a line about an input stream, when ffmpeg
// names the stream, and the colour codes it can write around both.
constexpr std::string_view kStreamPrefix = "[vist#";
constexpr std::string_view kStreamPrefixEnd = "] ";
constexpr std::string_view kColorStart = "\x1b[";
constexpr char kColorEnd = 'm';

std::string_view without_color(std::string_view line) {
  while (line.starts_with(kColorStart)) {
    const std::size_t end = line.find(kColorEnd);
    if (end == std::string_view::npos) return {};
    line.remove_prefix(end + 1);
  }
  return line;
}

// What follows `marker` in a line of ffmpeg's own that starts with it. The
// log also holds the source's metadata, where the same words mean nothing.
std::optional<std::string_view> after_marker(std::string_view line, std::string_view marker) {
  line = without_color(line);
  if (line.starts_with(kStreamPrefix)) {
    const std::size_t end = line.find(kStreamPrefixEnd);
    if (end == std::string_view::npos) return std::nullopt;
    line = without_color(line.substr(end + kStreamPrefixEnd.size()));
  }
  if (!line.starts_with(marker)) return std::nullopt;
  return line.substr(marker.size());
}

std::optional<std::int64_t> leading_integer(std::string_view text) {
  std::int64_t value = 0;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  if (result.ec != std::errc()) return std::nullopt;
  return value;
}

// The integer after `name`, which a space precedes; empty for "NOPTS".
std::optional<std::int64_t> field(std::string_view line, std::string_view name) {
  const std::size_t at = line.find(name);
  return at == std::string_view::npos ? std::nullopt
                                      : leading_integer(line.substr(at + name.size()));
}

struct Packet {
  std::int32_t stream_index = 0;
  std::optional<std::int64_t> pts;
  std::optional<std::int64_t> dts;
};

// `line` from the input number on: "0:1 type:video pkt_pts:... pkt_dts:...".
std::optional<Packet> video_packet(std::string_view line) {
  const std::size_t colon = line.find(':');
  if (colon == std::string_view::npos || line.find(" type:video ") == std::string_view::npos) {
    return std::nullopt;
  }
  const auto stream_index = leading_integer(line.substr(colon + 1));
  if (!stream_index || *stream_index < 0 ||
      *stream_index > std::numeric_limits<std::int32_t>::max()) {
    return std::nullopt;
  }
  return Packet{.stream_index = static_cast<std::int32_t>(*stream_index),
                .pts = field(line, " pkt_pts:"),
                .dts = field(line, " pkt_dts:")};
}

// What the log says about the one video stream the command read.
class PacketShifts {
 public:
  explicit PacketShifts(const std::string& log) {
    std::istringstream lines(log);
    std::optional<Packet> read;
    for (std::string text; std::getline(lines, text);) {
      if (const auto before = after_marker(text, kPacketRead)) {
        read = video_packet(*before);
      } else if (const auto after = after_marker(text, kPacketShifted)) {
        const auto shifted = video_packet(*after);
        if (read && shifted && read->stream_index == shifted->stream_index) add(*read, *shifted);
        read.reset();
      }
    }
  }

  // The frame whose shifted time is `pts`.
  [[nodiscard]] std::optional<SourceFrameId> source(std::int64_t pts,
                                                    media::Rational timebase) const {
    if (streams_.size() != 1) return std::nullopt;
    SourceFrameId frame{.stream_index = *streams_.begin(), .timebase = timebase};
    // One shift for everything read holds for a frame whose packet has no pts
    // of its own too. After a jump only the frame's own packet can tell.
    if (shifts_.size() == 1) {
      frame.pts = pts - *shifts_.begin();
      return frame;
    }
    const auto packet = source_pts_.find(pts);
    if (packet == source_pts_.end() || packet->second.size() != 1) return std::nullopt;
    frame.pts = *packet->second.begin();
    return frame;
  }

 private:
  void add(const Packet& read, const Packet& shifted) {
    streams_.insert(read.stream_index);
    if (read.pts && shifted.pts) {
      shifts_.insert(*shifted.pts - *read.pts);
      source_pts_[*shifted.pts].insert(*read.pts);
    } else if (read.dts && shifted.dts) {
      shifts_.insert(*shifted.dts - *read.dts);
    }
  }

  std::set<std::int32_t> streams_;
  std::set<std::int64_t> shifts_;
  std::map<std::int64_t, std::set<std::int64_t>> source_pts_;
};

}  // namespace

std::string source_frames_input_options() {
  // ffmpeg logs packets as information, and "repeat" keeps equal lines apart.
  return " -hide_banner -nostats -v repeat+info -debug_ts";
}

std::string source_frames_output_options(const SourceFramesOutputs& outputs) {
  // ptsi and tbi are the decoded frame's time and its timebase, before any
  // filter.
  return " -stats_enc_pre:v pipe:" + std::to_string(output_descriptor(outputs.pictures)) +
         " -stats_enc_pre_fmt:v '{ptsi} {tbi}'";
}

std::string source_frames_redirect(const SourceFramesOutputs& outputs) {
  return " 2>&" + std::to_string(output_descriptor(outputs.packets));
}

std::vector<std::optional<SourceFrameId>> parse_source_frames(const std::string& pictures,
                                                              const std::string& packets) {
  const PacketShifts shifts(packets);
  std::vector<std::optional<SourceFrameId>> frames;
  std::istringstream lines(pictures);
  for (std::string line; std::getline(lines, line);) {
    std::istringstream fields(line);
    std::int64_t pts = 0;
    media::Rational timebase;
    char slash = '\0';
    // A line of another form would shift every later picture.
    if (!(fields >> pts >> timebase.numerator >> slash >> timebase.denominator) || slash != '/') {
      break;
    }
    const bool known = pts != kNoPts && pts != kNoFrame && timebase.numerator > 0 &&
                       timebase.denominator > 0;
    frames.push_back(known ? shifts.source(pts, timebase) : std::nullopt);
  }
  return frames;
}

std::optional<SourceFrameId> first_decoded_frame(const std::string& packets,
                                                 media::Rational timebase) {
  std::istringstream lines(packets);
  for (std::string text; std::getline(lines, text);) {
    std::string_view line = without_color(text);
    // The decoder's lines stand after the names of the stream and the decoder.
    while (line.starts_with('[')) {
      const std::size_t end = line.find(kStreamPrefixEnd);
      if (end == std::string_view::npos) break;
      line = without_color(line.substr(end + kStreamPrefixEnd.size()));
    }
    if (!line.starts_with(kFrameDecoded)) continue;
    line.remove_prefix(kFrameDecoded.size());
    if (!line.starts_with(kDecodedPts)) return std::nullopt;
    const auto pts = leading_integer(line.substr(kDecodedPts.size()));
    if (!pts) return std::nullopt;
    return PacketShifts(packets).source(*pts, timebase);
  }
  return std::nullopt;
}

SourceFramesReader::SourceFramesReader(MultiOutputCommand& command,
                                       const SourceFramesOutputs& outputs)
    : command_(command), thread_([this, outputs] {
        try {
          texts_ = command_.read_all({outputs.pictures, outputs.packets});
        } catch (...) {
          error_ = std::current_exception();
        }
        command_.close(outputs.pictures);
        command_.close(outputs.packets);
      }) {}

SourceFramesReader::~SourceFramesReader() {
  if (!thread_.joinable()) return;
  command_.stop();
  thread_.join();
}

std::vector<std::optional<SourceFrameId>> SourceFramesReader::finish() {
  thread_.join();
  if (error_) std::rethrow_exception(error_);
  return parse_source_frames(texts_.at(0), texts_.at(1));
}

std::optional<SourceFrameId> source_frame_at(
    const std::vector<std::optional<SourceFrameId>>& frames, std::size_t index) {
  return index < frames.size() ? frames[index] : std::nullopt;
}

}  // namespace svp::vision::detail
