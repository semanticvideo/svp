#pragma once

// Which packaged records are a speaker's voice evidence (RC2 §16.2.8 policy
// step 1), decided by transcript.json diarization.status (RC2 §11.2). Shared
// by the voice producer and the validator.

#include <optional>
#include <string_view>

namespace svp::audio::voice_selection {

enum class VoiceEvidenceKind {
  // Final speaker segments of ordinary diarization.
  diarization_segments,
  // Observed word spans of a speaker the user declared to be the only one.
  declared_single_speaker_words,
  // Retained word intervals on the speaker's primary microphone stream.
  microphone_stream_words,
};

// The speaker ID the transcript writer gives words that no diarized speaker
// could be assigned to (RC2 §11.4). It is not one person: it has no evidence,
// never gets a voice vector, and is no other speaker's overlap.
inline constexpr std::string_view kUnassignedSpeakerId = "speaker_unknown";

// The diarization.status whose speaker is fabricated and supplies no evidence.
inline constexpr std::string_view kDiarizationFallbackStatus = "fallback_one_speaker";

// The canonical analysis WAV (RC2 §10.3): every speaker's waveform outside
// microphone mode, and every voice observation's.
inline constexpr std::string_view kAnalysisAudioRef = "media/audio/analysis_mono_16k.wav";

// The evidence a diarization.status supplies, or nullopt for a status with no
// voice evidence: the fallback, and every status of a diarization that did
// not complete.
[[nodiscard]] std::optional<VoiceEvidenceKind> voice_evidence_kind_of(
    std::string_view diarization_status);

// The voice_embedding.evidence_kind value.
[[nodiscard]] std::string_view voice_evidence_kind_name(VoiceEvidenceKind kind);

// The package entry that holds the kind's intervals.
[[nodiscard]] std::string_view voice_evidence_entry(VoiceEvidenceKind kind);

}  // namespace svp::audio::voice_selection
