#pragma once

// The voice processor record: its effective bounds, timeline and counts (RC2
// §16.2.8, Provenance; voice observation rule 7, last check).

#include "speaker_voice/voice_package.hpp"

namespace svp::validation::speaker_voice {

void check_voice_processor(const VoiceCheck& check);

}  // namespace svp::validation::speaker_voice
