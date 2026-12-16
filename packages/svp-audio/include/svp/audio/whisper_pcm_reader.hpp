#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace svp::audio {

// One PCM16 sample as the reader below gives it.
[[nodiscard]] constexpr float whisper_sample(std::int16_t pcm) {
  return static_cast<float>(pcm) / 32768.0F;
}

[[nodiscard]] std::vector<float> read_whisper_pcm16_mono_wav(
    const std::filesystem::path& wav_path);

}  // namespace svp::audio
