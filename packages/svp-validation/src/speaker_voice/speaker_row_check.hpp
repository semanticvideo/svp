#pragma once

// The embedding rows of speaker voice vectors against the samples their
// speakers were embedded from (RC2 §16.2.2, §16.2.8).

#include "speaker_voice/voice_package.hpp"

namespace svp::validation::speaker_voice {

void check_speaker_rows(const VoiceCheck& check);

}  // namespace svp::validation::speaker_voice
