#pragma once

// The voice processor record (RC2 §16.2.8, Provenance).

#include "speaker_voice/voice_sources.hpp"
#include "svp/audio/speaker_voice_embedding.hpp"
#include "svp/audio/voice_selection/voice_evidence_kind.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace svp::audio::speaker_voice {

// `evidence` is empty for the diarization fallback, which has none.
[[nodiscard]] nlohmann::json voice_processor_record(
    std::optional<voice_selection::VoiceEvidenceKind> evidence, const VoiceSources& sources,
    const std::map<std::string, SpeakerVoiceOutcome>& outcomes,
    const std::vector<SpeakerVoiceObservationRecord>& observations,
    const SpeakerVoiceModelIdentity& model);

}  // namespace svp::audio::speaker_voice
