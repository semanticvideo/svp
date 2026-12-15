#include "speaker_voice/speaker_row_check.hpp"

#include "svp/package/embedding_input_kind.hpp"

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

// The row's interval is the media-time envelope of the selected samples.
void check_speaker_row(const VoiceCheck& check, const EmbeddingRowRecord& row) {
  const auto* speaker = check.package.speakers().find(row.input_ref);
  const auto* voice =
      speaker != nullptr ? object_field(speaker->value, "voice_embedding") : nullptr;
  if (voice == nullptr || json_string_field(*voice, "status") != kStatusEmbedded) {
    return;  // Reference and coverage validation report a row without an embedded speaker.
  }
  const auto source = json_string_field(*voice, "source_audio_ref");
  const auto ranges_value = voice->find("selected_sample_ranges");
  const auto ranges = ranges_value != voice->end() ? sample_ranges(*ranges_value) : std::nullopt;
  const auto timeline =
      source.has_value() ? check.package.timelines().confirmed(*source) : std::nullopt;
  if (!timeline.has_value() || !ranges.has_value()) {
    return;  // The speaker check reports incomplete voice evidence.
  }
  const auto envelope = selection::media_envelope_of(*ranges, *timeline);
  if (!envelope.has_value() || row.start_us != envelope->start_us ||
      row.end_us != envelope->end_us) {
    EmbeddingRowReference{check.findings, row}.unresolved(
        "row interval is not the envelope of the speaker's selected samples");
  }
}

}  // namespace

void check_speaker_rows(const VoiceCheck& check) {
  for (const auto& row : check.category.records.rows) {
    if (row.kind == svp::package::EmbeddingInputKind::speaker_voice) check_speaker_row(check, row);
  }
}

}  // namespace svp::validation::speaker_voice
