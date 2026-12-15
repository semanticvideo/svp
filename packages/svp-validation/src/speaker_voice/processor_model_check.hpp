#pragma once

// The voice processor record names the model that ran, how it ran, and what
// it read and wrote (RC2 §16.2.8, Provenance), and the voice embedding set
// names the same model.

#include "speaker_voice/voice_package.hpp"

namespace svp::validation::speaker_voice {

void check_processor_model(const VoiceCheck& check, const JsonLineRecord& processor);

}  // namespace svp::validation::speaker_voice
