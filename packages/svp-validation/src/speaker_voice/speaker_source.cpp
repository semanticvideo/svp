#include "speaker_voice/speaker_source.hpp"

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

// The processor record's source when it has exactly one.
std::optional<std::string> only_source(const nlohmann::json& processor) {
  const auto found = processor.find("sources");
  if (found == processor.end() || !found->is_array() || found->size() != 1) return std::nullopt;
  return json_string_field((*found)[0], "source_audio_ref");
}

}  // namespace

SpeakerVoiceSource speaker_voice_source(const VoicePackage& package,
                                        const nlohmann::json& speaker) {
  const auto* voice = object_field(speaker, "voice_embedding");
  if (voice == nullptr) return {};
  const auto recorded = json_string_field(*voice, "source_audio_ref");
  const auto& streams = package.microphone_stream_audio_refs();
  if (package.evidence_kind() == selection::VoiceEvidenceKind::microphone_stream_words &&
      !streams.empty()) {
    const auto stream = json_string_field(speaker, "source_audio_stream_id");
    const auto mapped = stream.has_value() ? streams.find(*stream) : streams.end();
    if (mapped == streams.end()) {
      return {.source_audio_ref = std::nullopt,
              .defect = "speaker's primary microphone stream has no analysis audio"};
    }
    if (recorded.has_value() && *recorded != mapped->second) {
      return {.source_audio_ref = std::nullopt,
              .defect = "speaker voice source is not the analysis audio of the speaker's primary "
                        "microphone stream"};
    }
    return {.source_audio_ref = mapped->second, .defect = {}};
  }
  if (recorded.has_value()) return {.source_audio_ref = recorded, .defect = {}};
  const auto* processor = package.voice_processor(*voice);
  return {.source_audio_ref = processor != nullptr ? only_source(*processor) : std::nullopt,
          .defect = {}};
}

}  // namespace svp::validation::speaker_voice
