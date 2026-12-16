#include "svp/media/audio_decoder_availability.hpp"

#include "command_output.hpp"

#include <algorithm>
#include <map>
#include <sstream>
#include <stdexcept>

namespace svp::media {
namespace {

// `ffmpeg -codecs` prints a legend, this rule, then one codec a line: its
// capability flags, its name, and a description. FFprobe reports the same
// names as codec_name.
constexpr std::string_view kCodecListRule = "-------";
// The flags are a fixed-width column; the first one says FFmpeg decodes it.
constexpr std::size_t kCodecFlagCount = 6;
constexpr char kDecodingFlag = 'D';

constexpr std::string_view kUndetermined =
    "cannot determine which audio streams FFmpeg can decode: ";

std::map<std::string, bool> decodable_by_codec(std::string_view ffmpeg_codec_list) {
  std::map<std::string, bool> decodable;
  std::istringstream lines{std::string(ffmpeg_codec_list)};
  bool past_legend = false;
  for (std::string line; std::getline(lines, line);) {
    std::istringstream words(line);
    std::string flags;
    std::string name;
    words >> flags >> name;
    if (!past_legend) {
      past_legend = flags == kCodecListRule;
      continue;
    }
    if (flags.size() == kCodecFlagCount && !name.empty()) {
      decodable[name] = flags.front() == kDecodingFlag;
    }
  }
  return decodable;
}

}  // namespace

std::string describe_audio_stream(const AudioStreamProbe& stream) {
  return stream.id + " (" +
         (stream.codec_name.empty() ? std::string("unidentified codec") : stream.codec_name) + ")";
}

void mark_audio_decoders(MediaProbe& probe, std::string_view ffmpeg_codec_list) {
  if (probe.audio_streams.empty()) {
    return;
  }
  const std::map<std::string, bool> decodable = decodable_by_codec(ffmpeg_codec_list);
  if (decodable.empty()) {
    throw std::runtime_error(std::string(kUndetermined) + "ffmpeg -codecs listed no codecs");
  }
  std::string without_decoder;
  for (AudioStreamProbe& stream : probe.audio_streams) {
    if (!stream.codec_name_stated) {
      throw std::runtime_error(std::string(kUndetermined) + "the probe JSON has no codec_name for " +
                               stream.id + "; state the one ffprobe reports");
    }
    if (stream.codec_name.empty()) {
      stream.has_decoder = false;
    } else {
      const auto found = decodable.find(stream.codec_name);
      if (found == decodable.end()) {
        throw std::runtime_error(std::string(kUndetermined) + "ffmpeg -codecs does not list " +
                                 describe_audio_stream(stream) +
                                 "; use ffmpeg and ffprobe from the same FFmpeg release");
      }
      stream.has_decoder = found->second;
    }
    if (!stream.has_decoder) {
      without_decoder += (without_decoder.empty() ? "" : ", ") + describe_audio_stream(stream);
    }
  }
  if (std::none_of(probe.audio_streams.begin(), probe.audio_streams.end(),
                   [](const AudioStreamProbe& stream) { return stream.has_decoder; })) {
    throw std::runtime_error(
        "the source has audio, but FFmpeg has no decoder for any of its audio streams: " +
        without_decoder);
  }
}

void resolve_audio_decoders(MediaProbe& probe, const std::filesystem::path& ffmpeg_path) {
  if (probe.audio_streams.empty()) {
    return;
  }
  std::string codec_list;
  try {
    codec_list = read_command_output(
        shell_quote(ffmpeg_path) + " -hide_banner -codecs 2>/dev/null", "ffmpeg -codecs");
  } catch (const std::exception& error) {
    throw std::runtime_error(std::string(kUndetermined) + error.what());
  }
  mark_audio_decoders(probe, codec_list);
}

}  // namespace svp::media
