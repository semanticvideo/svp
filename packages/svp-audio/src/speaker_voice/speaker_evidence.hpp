#pragma once

// Each speaker's voice evidence from the staged transcript (RC2 §16.2.8
// policy step 1).

#include "speaker_voice/voice_sources.hpp"
#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/audio/voice_selection/voice_evidence_kind.hpp"
#include "svp/audio/voice_selection/voice_sample_range.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace svp::audio::speaker_voice {

// One speaker's intervals on one source.
struct SpeakerEvidence {
  std::string speaker_id;
  // Empty for the unassigned speaker (kUnassignedSpeakerId), which has no
  // voice of its own and so no evidence.
  std::string source_audio_ref;
  std::vector<voice_selection::SampleRange> ranges;
};

// In speakers.jsonl order.
[[nodiscard]] std::vector<SpeakerEvidence> speaker_evidence(
    const SpeakerVoiceEmbeddingRequest& request, voice_selection::VoiceEvidenceKind kind,
    const std::vector<nlohmann::json>& speakers, VoiceSources& sources);

}  // namespace svp::audio::speaker_voice
