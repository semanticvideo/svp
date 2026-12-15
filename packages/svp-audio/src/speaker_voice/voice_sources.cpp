#include "speaker_voice/voice_sources.hpp"

#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <utility>

namespace svp::audio::speaker_voice {
namespace {

namespace selection = voice_selection;
using namespace sherpa_diarization_internal;

// The analysis WAVs are written on the package timeline: sample zero is
// media time zero (audio_extraction_plan.cpp timeline normalization).
constexpr std::int64_t kAnalysisMediaTimeOriginUs = 0;

}  // namespace

VoiceSources::VoiceSources(std::filesystem::path staging_dir)
    : staging_dir_(std::move(staging_dir)) {}

const VoiceSource& VoiceSources::at(const std::string& ref) {
  auto found = sources_.find(ref);
  if (found != sources_.end()) return found->second;
  VoiceSource source;
  try {
    source.wav = read_pcm_s16le_mono_wav_info(staging_dir_ / ref);
  } catch (const std::exception& error) {
    throw SpeakerVoiceEmbeddingError("cannot read voice source " + ref + ": " + error.what());
  }
  source.timeline = {.sample_rate_hz = selection::kVoiceContractSampleRateHz,
                     .media_time_origin_us = kAnalysisMediaTimeOriginUs,
                     .analyzed_sample_count = static_cast<std::int64_t>(source.wav.sample_count)};
  return sources_.emplace(ref, std::move(source)).first->second;
}

nlohmann::json VoiceSources::provenance() const {
  nlohmann::json list = nlohmann::json::array();
  for (const auto& [ref, source] : sources_) {
    list.push_back({{"source_audio_ref", ref},
                    {"sample_rate_hz", source.timeline.sample_rate_hz},
                    {"media_time_origin_us", source.timeline.media_time_origin_us},
                    {"analyzed_sample_count", source.timeline.analyzed_sample_count}});
  }
  return list;
}

std::vector<float> read_selected_samples(const VoiceSource& source,
                                         const std::vector<selection::SampleRange>& ranges) {
  std::vector<float> samples;
  for (const selection::SampleRange& range : ranges) {
    const std::vector<float> piece = read_pcm_s16le_mono_wav_range(
        source.wav, static_cast<std::size_t>(range.start), static_cast<std::size_t>(range.end));
    if (piece.size() != static_cast<std::size_t>(range.length())) {
      throw SpeakerVoiceEmbeddingError("the voice source ended inside a selected range");
    }
    samples.insert(samples.end(), piece.begin(), piece.end());
  }
  return samples;
}

}  // namespace svp::audio::speaker_voice
