#pragma once

#include "svp/media/media_probe.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace svp::media {

// Sets AudioStreamProbe::has_decoder on every audio stream from what
// `ffmpeg -codecs` printed. A stream whose codec FFprobe could not name has
// no decoder: FFmpeg selects a decoder by codec. Throws when the list can't
// answer for a stream's codec, when a precomputed probe doesn't state it, or
// when no audio stream has a decoder. Says nothing about whether a stream's
// data is sound.
void mark_audio_decoders(MediaProbe& probe, std::string_view ffmpeg_codec_list);

// mark_audio_decoders() with the list of the FFmpeg that will decode the
// source. Runs nothing for a source without audio streams.
void resolve_audio_decoders(MediaProbe& probe, const std::filesystem::path& ffmpeg_path);

// The stream's ID and codec, for a message.
[[nodiscard]] std::string describe_audio_stream(const AudioStreamProbe& stream);

}  // namespace svp::media
