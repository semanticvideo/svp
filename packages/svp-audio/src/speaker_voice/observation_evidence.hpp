#pragma once

// Diarization's voice observations as packaged records and vectors (RC2
// §16.2.8, voice observation records).

#include "speaker_voice/voice_sources.hpp"
#include "svp/audio/speaker_voice_embedding.hpp"

#include <vector>

namespace svp::audio::speaker_voice {

struct ObservationEvidence {
  // In ID order.
  std::vector<SpeakerVoiceObservationRecord> records;
  // One per embedded record, in the same order.
  std::vector<SpeakerVoiceVector> vectors;
};

// Throws SpeakerVoiceEmbeddingError when an observation has no embedding
// outcome or resolves to no package speaker.
[[nodiscard]] ObservationEvidence observation_evidence(const SpeakerVoiceEmbeddingRequest& request,
                                                       VoiceSources& sources);

}  // namespace svp::audio::speaker_voice
