#pragma once

// A speaker_voice category omitted by request (RC2 §16.2.8, Recorded
// omission). Rows, owning references and the observation file are the shared
// omission check's.

#include "speaker_voice/voice_package.hpp"

namespace svp::validation::speaker_voice {

void check_omission(const VoiceCheck& check);

}  // namespace svp::validation::speaker_voice
