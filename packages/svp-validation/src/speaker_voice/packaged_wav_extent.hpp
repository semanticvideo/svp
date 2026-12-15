#pragma once

// The sample rate and sample count a packaged PCM WAV declares, read from its
// header alone.

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>

namespace svp::validation::speaker_voice {

struct WavExtent {
  std::int64_t sample_rate_hz = 0;
  std::int64_t sample_count = 0;
};

// nullopt when the entry cannot be read, is not 16-bit mono PCM WAV (RC2
// §10.3), or declares more samples than the entry holds.
[[nodiscard]] std::optional<WavExtent> packaged_wav_extent(
    const std::filesystem::path& package_path, std::string_view entry);

}  // namespace svp::validation::speaker_voice
