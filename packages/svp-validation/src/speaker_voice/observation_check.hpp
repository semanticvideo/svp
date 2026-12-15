#pragma once

// The voice observation records (RC2 §16.2.8, voice observation rules 1 to 7).

#include "speaker_voice/voice_package.hpp"

namespace svp::validation::speaker_voice {

void check_observations(const VoiceCheck& check);

}  // namespace svp::validation::speaker_voice
