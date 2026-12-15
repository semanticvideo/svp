#include "speaker_voice/speaker_evidence.hpp"

#include "speaker_voice/staged_records.hpp"

#include <map>
#include <optional>
#include <string_view>
#include <utility>

namespace svp::audio::speaker_voice {

namespace selection = voice_selection;

std::vector<SpeakerEvidence> speaker_evidence(const SpeakerVoiceEmbeddingRequest& request,
                                              selection::VoiceEvidenceKind kind,
                                              const std::vector<nlohmann::json>& speakers,
                                              VoiceSources& sources) {
  std::vector<SpeakerEvidence> evidence;
  std::map<std::string, std::size_t> index_of;
  for (const nlohmann::json& speaker : speakers) {
    SpeakerEvidence entry;
    entry.speaker_id = string_field(speaker, "id", kSpeakersEntry);
    if (entry.speaker_id == selection::kUnassignedSpeakerId) {
      evidence.push_back(std::move(entry));
      continue;
    }
    if (kind == selection::VoiceEvidenceKind::microphone_stream_words) {
      const std::string stream = string_field(speaker, "source_audio_stream_id", kSpeakersEntry);
      const auto ref = request.microphone_stream_audio_refs.find(stream);
      if (ref == request.microphone_stream_audio_refs.end()) {
        throw SpeakerVoiceEmbeddingError("speaker " + entry.speaker_id +
                                         " has no staged analysis audio for " + stream);
      }
      entry.source_audio_ref = ref->second;
    } else {
      entry.source_audio_ref = std::string(selection::kAnalysisAudioRef);
    }
    index_of[entry.speaker_id] = evidence.size();
    evidence.push_back(std::move(entry));
  }
  const std::string_view entry_name = selection::voice_evidence_entry(kind);
  for (const nlohmann::json& record : read_records(request.staging_dir, entry_name)) {
    const auto speaker = index_of.find(string_field(record, "speaker_id", entry_name));
    if (speaker == index_of.end()) continue;
    SpeakerEvidence& owner = evidence[speaker->second];
    const std::optional<selection::SampleRange> range = selection::sample_range_inside(
        integer_field(record, "start_us", entry_name), integer_field(record, "end_us", entry_name),
        sources.at(owner.source_audio_ref).timeline);
    if (range.has_value()) owner.ranges.push_back(*range);
  }
  return evidence;
}

}  // namespace svp::audio::speaker_voice
