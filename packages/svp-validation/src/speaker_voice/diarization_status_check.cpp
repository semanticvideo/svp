#include "speaker_voice/diarization_status_check.hpp"

namespace svp::validation::speaker_voice {

void check_diarization_status(const VoiceCheck& check) {
  if (!check.package.transcript_readable()) {
    return;  // The missing or unreadable transcript is the primary defect.
  }
  for (const auto& speaker : check.package.speakers().records) {
    if (json_string_field(speaker.value, "diarization_status").value_or("") !=
        check.package.diarization_status()) {
      check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                            "speaker diarization_status is not the transcript's",
                            json_string_field(speaker.value, "id").value_or(""));
    }
  }
}

}  // namespace svp::validation::speaker_voice
