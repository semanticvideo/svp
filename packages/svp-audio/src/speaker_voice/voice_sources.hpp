#pragma once

// The staged analysis WAVs voice evidence is on, and their timelines.

#include "sherpa_diarization/private.hpp"
#include "svp/audio/voice_selection/voice_sample_range.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace svp::audio::speaker_voice {

// The analysis waveform every speaker shares outside microphone mode.
inline constexpr std::string_view kAnalysisAudioRef = "media/audio/analysis_mono_16k.wav";

struct VoiceSource {
  sherpa_diarization_internal::PcmS16MonoWavInfo wav;
  voice_selection::VoiceSampleTimeline timeline;
};

class VoiceSources {
 public:
  explicit VoiceSources(std::filesystem::path staging_dir);

  // The WAV at a package-relative reference, opened once.
  const VoiceSource& at(const std::string& ref);

  // The processor record's sources: every WAV opened so far.
  [[nodiscard]] nlohmann::json provenance() const;

 private:
  std::filesystem::path staging_dir_;
  std::map<std::string, VoiceSource> sources_;
};

// The PCM of `ranges`, concatenated in order.
[[nodiscard]] std::vector<float> read_selected_samples(
    const VoiceSource& source, const std::vector<voice_selection::SampleRange>& ranges);

}  // namespace svp::audio::speaker_voice
