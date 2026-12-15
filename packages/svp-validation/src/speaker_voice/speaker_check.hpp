#pragma once

// Each speaker's voice_embedding object against its status rules and the
// replayed selection (RC2 §11.4, §16.2.8 policy steps 1 to 4).

#include "speaker_voice/voice_package.hpp"

namespace svp::validation::speaker_voice {

void check_speakers(const VoiceCheck& check);

}  // namespace svp::validation::speaker_voice
