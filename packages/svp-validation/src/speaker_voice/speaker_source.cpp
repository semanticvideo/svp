#include "speaker_voice/speaker_source.hpp"

#include <utility>

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

bool microphone_mode(const VoicePackage& package) {
  return package.evidence_kind() == selection::VoiceEvidenceKind::microphone_stream_words;
}

}  // namespace

std::optional<std::string> speaker_waveform_ref(const VoicePackage& package,
                                                const nlohmann::json& speaker) {
  if (!microphone_mode(package)) return std::string{selection::kAnalysisAudioRef};
  if (package.leaves_out_microphone_map()) {
    const auto* voice = object_field(speaker, "voice_embedding");
    return voice != nullptr ? json_string_field(*voice, "source_audio_ref") : std::nullopt;
  }
  const auto& streams = package.microphone_stream_audio_refs();
  const auto stream = json_string_field(speaker, "source_audio_stream_id");
  const auto mapped = stream.has_value() ? streams.find(*stream) : streams.end();
  return mapped != streams.end() ? std::optional{mapped->second} : std::nullopt;
}

std::set<std::string> voice_waveform_refs(const VoicePackage& package) {
  if (!microphone_mode(package)) return {std::string{selection::kAnalysisAudioRef}};
  std::set<std::string> refs;
  if (package.leaves_out_microphone_map()) {
    for (const auto& speaker : package.speakers().records) {
      if (auto ref = speaker_waveform_ref(package, speaker.value)) refs.insert(*std::move(ref));
    }
    return refs;
  }
  for (const auto& [stream, ref] : package.microphone_stream_audio_refs()) refs.insert(ref);
  return refs;
}

}  // namespace svp::validation::speaker_voice
