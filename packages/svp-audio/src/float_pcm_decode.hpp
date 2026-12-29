#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string_view>

namespace svp::audio {

// Receives whole interleaved float frames as the decoder produces them.
using FloatPcmSink = std::function<void(const float* interleaved_pcm,
                                        std::int64_t frame_count)>;

// Decodes the first audio stream of `audio_path` through ffmpeg to 32-bit
// float PCM at the file's native sample rate and channel layout, streaming
// whole frames into `sink` so a long file never has to fit in memory.
// `purpose` names the measurement in error messages. Throws when ffmpeg fails,
// stalls, or cannot be started.
void decode_float_pcm(const std::filesystem::path& ffmpeg_path,
                      const std::filesystem::path& audio_path,
                      std::int32_t channels,
                      std::string_view purpose,
                      const FloatPcmSink& sink);

}  // namespace svp::audio
