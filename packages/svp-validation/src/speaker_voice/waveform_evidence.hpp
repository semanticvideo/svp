#pragma once

// Every speaker's voice evidence (RC2 §16.2.8 policy steps 1 and 2), grouped
// by the waveform it is on: overlap with another speaker only exists on one
// waveform.

#include "speaker_voice/exclusive_speech.hpp"
#include "speaker_voice/voice_package.hpp"

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace svp::validation::speaker_voice {

class WaveformEvidence {
 public:
  explicit WaveformEvidence(VoicePackage& package);

  // False when the mode has no evidence or its records cannot be read.
  [[nodiscard]] bool readable() const { return readable_; }

  // The speaker's evidence that no other speaker on its waveform shares, or
  // nullptr when the speaker has no waveform or the package does not confirm
  // the waveform's timeline. speaker_unknown is not one person: it has no
  // evidence and is nobody's overlap.
  [[nodiscard]] const std::vector<svp::audio::voice_selection::SampleRange>* exclusive_ranges(
      const std::string& speaker_id);

  // Over every waveform asked about so far.
  [[nodiscard]] const ExclusiveSpeechWork& work() const { return work_; }

 private:
  struct Waveform {
    std::string ref;
    std::vector<SpeakerInterval> intervals;
    std::size_t speaker_count = 0;
    // Computed when its first speaker is asked about.
    bool swept = false;
    std::optional<ExclusiveSpeech> speech;
  };
  struct Speaker {
    Waveform* waveform = nullptr;
    std::size_t number = 0;
  };

  [[nodiscard]] bool read_intervals();

  VoicePackage& package_;
  bool readable_ = false;
  std::map<std::string, Waveform> waveforms_;
  std::map<std::string, Speaker> speakers_;
  ExclusiveSpeechWork work_;
};

}  // namespace svp::validation::speaker_voice
