#pragma once

// Generated QuickTime clips with two audio streams, one AAC and one PCM,
// whose PCM sample entry can be given another codec tag. FFmpeg picks a
// stream's decoder from that tag, so the rewritten stream is one it has no
// decoder for, or one whose decoder refuses the data.

#include "real_media_fixture.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace svp::builder::test {

// Sample entry tags. kPcmTag is what the clip is written with.
inline constexpr std::string_view kPcmTag = "sowt";
// A codec FFmpeg has no decoder for.
inline constexpr std::string_view kUndecodableTag = "apac";
// AC-3: FFmpeg has its decoder, which finds no AC-3 frames in the PCM data.
inline constexpr std::string_view kDamagedTag = "ac-3";

enum class PcmStreamPosition { first, second };

// Replaces the tag of the sample entries tagged `from`. An entry's tag
// follows its stsd box's type, version and flags, entry count, and the
// entry's own size.
inline void rewrite_sample_entry_tag(const std::filesystem::path& file, std::string_view from,
                                     std::string_view to) {
  constexpr std::string_view kSampleDescriptions = "stsd";
  constexpr std::size_t kTagOffset = 16;
  std::ifstream input(file, std::ios::binary);
  std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  std::size_t rewritten = 0;
  for (std::size_t box = bytes.find(kSampleDescriptions); box != std::string::npos;
       box = bytes.find(kSampleDescriptions, box + 1)) {
    if (bytes.compare(box + kTagOffset, from.size(), from) == 0) {
      bytes.replace(box + kTagOffset, to.size(), to);
      ++rewritten;
    }
  }
  if (rewritten != 1) {
    throw std::runtime_error("expected one sample entry tagged " + std::string(from));
  }
  std::ofstream(file, std::ios::binary) << bytes;
}

// A short clip with an AAC and a PCM stream, the PCM one tagged `pcm_tag`.
inline void write_two_audio_stream_clip(const RealMedia& media,
                                        const std::filesystem::path& clip,
                                        PcmStreamPosition pcm, std::string_view pcm_tag) {
  const bool pcm_first = pcm == PcmStreamPosition::first;
  const std::string command =
      "\"" + media.ffmpeg.string() + "\" -nostdin -loglevel error -y -i \"" +
      media.clip.string() + "\" -f lavfi -i sine=frequency=880:sample_rate=48000:duration=" +
      std::to_string(kRealClipSeconds) +
      (pcm_first ? " -map 0:v -map 1:a -map 0:a -c copy -c:a:0 pcm_s16le"
                 : " -map 0:v -map 0:a -map 1:a -c copy -c:a:1 pcm_s16le") +
      " \"" + clip.string() + "\"";
  if (std::system(command.c_str()) != 0) {
    throw std::runtime_error("could not write the test clip: " + command);
  }
  if (pcm_tag != kPcmTag) {
    rewrite_sample_entry_tag(clip, kPcmTag, pcm_tag);
  }
}

}  // namespace svp::builder::test
