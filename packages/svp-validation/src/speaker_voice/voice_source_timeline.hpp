#pragma once

// Whether the package itself confirms the timeline a voice processor record
// gives a source, so that no check computes on numbers only the record
// claims.

#include "embedding_source_layers.hpp"
#include "svp/audio/voice_selection/voice_sample_range.hpp"

#include <string_view>

namespace svp::validation::speaker_voice {

// Against the packaged analysis WAV, which RC2 §10.3 requires of every SVP:
// the same sample rate and sample count. A sidecar package carries no
// replayable audio; there the recorded samples must be at the voice contract
// rate and end within the waveform records' media time, which span the
// analysis audio and are kept.
[[nodiscard]] bool package_confirms_timeline(
    EmbeddingSourceLayers& layers, std::string_view source_audio_ref,
    const svp::audio::voice_selection::VoiceSampleTimeline& timeline);

}  // namespace svp::validation::speaker_voice
