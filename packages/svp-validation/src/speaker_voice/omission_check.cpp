#include "speaker_voice/omission_check.hpp"

namespace svp::validation::speaker_voice {
namespace {

// Voice sets use modality voice (RC2 §16.2.8).
constexpr std::string_view kVoiceModality = "voice";

}  // namespace

void check_omission(const VoiceCheck& check) {
  for (const auto& [id, set] : check.category.records.sets) {
    if (set.modality == kVoiceModality) {
      check.findings.add(kCodeEmbeddingRecordInvalid, entry_report_path(kEmbeddingSetsEntry),
                         "a voice embedding set exists while speaker_voice is omitted by request",
                         id);
    }
  }
  for (const auto* record : check.package.voice_processors()) {
    check.findings.add(kCodeEmbeddingRecordInvalid,
                       record_report_path(kProcessorsEntry, record->line),
                       "a voice processor record exists while speaker_voice is omitted by request",
                       json_string_field(record->value, "id").value_or(""));
  }
  for (const auto& speaker : check.package.speakers().records) {
    const auto* voice = object_field(speaker.value, "voice_embedding");
    if (voice == nullptr || json_string_field(*voice, "status") != kStatusOmittedByRequest ||
        voice->size() != 1) {
      check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                            "speaker does not record its voice embedding as omitted by request",
                            json_string_field(speaker.value, "id").value_or(""));
    }
  }
}

}  // namespace svp::validation::speaker_voice
