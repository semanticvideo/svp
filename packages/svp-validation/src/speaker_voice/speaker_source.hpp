#pragma once

// Which analysis audio a speaker's voice evidence is on (RC2 §11.4, §16.2.8
// policy step 1).

#include "speaker_voice/voice_package.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace svp::validation::speaker_voice {

struct SpeakerVoiceSource {
  // nullopt when the package does not say, which an insufficient_speech row
  // may leave open (RC2 §11.4 rule 3).
  std::optional<std::string> source_audio_ref;
  // Nonempty when the package contradicts itself about the source.
  std::string_view defect;
};

// In microphone mode the analysis audio of the speaker's primary stream where
// the package maps streams to audio; otherwise the recorded source_audio_ref,
// or the only source of the voice processor record.
[[nodiscard]] SpeakerVoiceSource speaker_voice_source(const VoicePackage& package,
                                                      const nlohmann::json& speaker);

}  // namespace svp::validation::speaker_voice
