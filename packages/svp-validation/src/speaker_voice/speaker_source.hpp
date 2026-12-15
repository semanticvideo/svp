#pragma once

// Which analysis audio voice evidence is on (RC2 §11.4, §16.2.8 policy
// step 1). The package's mode decides it; a record can only agree.

#include "speaker_voice/voice_package.hpp"

#include <optional>
#include <set>
#include <string>

namespace svp::validation::speaker_voice {

// The speaker's waveform: in microphone mode the analysis audio of its
// primary stream, or nullopt when the package maps that stream to none;
// otherwise always the canonical analysis WAV. In a sidecar that left the
// stream map out, the source a microphone speaker records stands.
[[nodiscard]] std::optional<std::string> speaker_waveform_ref(const VoicePackage& package,
                                                              const nlohmann::json& speaker);

// Every waveform voice evidence of this package can be on.
[[nodiscard]] std::set<std::string> voice_waveform_refs(const VoicePackage& package);

}  // namespace svp::validation::speaker_voice
