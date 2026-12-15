#include "speaker_voice/voice_source_timeline.hpp"

#include "json_record_fields.hpp"
#include "speaker_voice/packaged_wav_extent.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <algorithm>
#include <cstdint>

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

constexpr std::string_view kWaveformEntry = "media/audio/waveform.jsonl";

constexpr std::int64_t kMicrosecondsPerSecond = 1'000'000;

// The media time the waveform records reach. The builder ends the last one at
// its sample count in whole microseconds, rounded down.
std::int64_t waveform_end_us(EmbeddingSourceLayers& layers) {
  std::int64_t end_us = 0;
  for (const auto& record : layers.layer(kWaveformEntry, "id").records) {
    end_us = std::max(end_us, json_integer_field(record.value, "end_us").value_or(0));
  }
  return end_us;
}

}  // namespace

bool package_confirms_timeline(EmbeddingSourceLayers& layers, std::string_view source_audio_ref,
                               const selection::VoiceSampleTimeline& timeline) {
  if (timeline.sample_rate_hz != selection::kVoiceContractSampleRateHz) {
    return false;
  }
  if (layers.has_entry(source_audio_ref)) {
    const auto wav = packaged_wav_extent(layers.package_path(), source_audio_ref);
    return wav.has_value() && wav->sample_rate_hz == timeline.sample_rate_hz &&
           wav->sample_count == timeline.analyzed_sample_count;
  }
  // Wide enough for any recorded count: 2^63 * 1e6 stays below 2^83.
  return static_cast<__int128>(timeline.analyzed_sample_count) * kMicrosecondsPerSecond /
             timeline.sample_rate_hz <=
         waveform_end_us(layers);
}

}  // namespace svp::validation::speaker_voice
