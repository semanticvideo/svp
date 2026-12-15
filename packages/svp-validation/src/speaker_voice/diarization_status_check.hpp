#pragma once

// Each speaker row's diarization_status against transcript.json's (RC2 §11.4:
// the two are equal, so a row cannot pass an observed speaker off as a
// fallback one or the other way round). It holds whatever the row's voice
// status, and for a package that omits speaker voices.

#include "speaker_voice/voice_package.hpp"

namespace svp::validation::speaker_voice {

void check_diarization_status(const VoiceCheck& check);

}  // namespace svp::validation::speaker_voice
