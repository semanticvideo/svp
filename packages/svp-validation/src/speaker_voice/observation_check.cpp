#include "speaker_voice/observation_check.hpp"

#include "svp/audio/voice_selection/voice_observation_evidence.hpp"
#include "svp/audio/voice_selection/voice_observation_id.hpp"

#include <set>

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

constexpr std::string_view kVoiceObservationSchemaFile = "speaker-voice-observation.schema.json";

// The ID the record's own ordinals give it.
std::string observation_id(const nlohmann::json& record) {
  if (json_string_field(record, "source_unit") == selection::kFallbackChunkUnit) {
    return selection::chunk_voice_observation_id(
        json_integer_field(record, "chunk_ordinal").value_or(-1));
  }
  return selection::window_voice_observation_id(
      json_integer_field(record, "window_index").value_or(-1),
      json_integer_field(record, "observation_ordinal").value_or(-1));
}

std::string_view evidence_defect_cause(selection::VoiceObservationEvidenceDefect defect) {
  using Defect = selection::VoiceObservationEvidenceDefect;
  switch (defect) {
    case Defect::none: break;
    case Defect::no_sampled_ranges:
      return "embedded voice observation record has no sampled ranges";
    case Defect::empty_range: return "voice observation record has an empty sampled range";
    case Defect::ranges_not_canonical:
      return "voice observation record's sampled ranges are not canonical";
    case Defect::range_outside_analyzed_extent:
      return "voice observation record samples outside the analyzed sample extent";
    case Defect::sample_count_mismatch:
      return "voice observation record's sample count differs from its ranges";
    case Defect::embedded_below_minimum:
      return "embedded voice observation record has fewer samples than the minimum";
    case Defect::below_minimum_reaches_minimum:
      return "below_minimum voice observation record reaches the minimum";
    case Defect::envelope_mismatch:
      return "voice observation record's interval is not the envelope of its ranges";
  }
  return "";
}

void check_observation(const VoiceCheck& check, const JsonLineRecord& record) {
  const auto& value = record.value;
  const auto id = json_string_field(value, "id").value_or("");
  const auto unit = json_string_field(value, "source_unit");
  const bool windowed = unit == selection::kWindowObservationUnit;
  const bool fields_match_unit =
      windowed ? json_has_field(value, "window_index") &&
                     json_has_field(value, "observation_ordinal") &&
                     !json_has_field(value, "chunk_ordinal")
               : json_has_field(value, "chunk_ordinal") && !json_has_field(value, "window_index") &&
                     !json_has_field(value, "observation_ordinal");
  if (!fields_match_unit || observation_id(value) != id) {
    check.observation_finding(record.line,
                              "voice observation record's ID or ordinals disagree with its "
                              "source unit",
                              id);
  }

  const auto speaker_ids = value.find("speaker_ids");
  if (speaker_ids != value.end() && speaker_ids->is_array()) {
    std::set<std::string> listed;
    bool ordered = true;
    for (const auto& speaker : *speaker_ids) {
      if (!speaker.is_string()) continue;
      const auto speaker_id = speaker.get<std::string>();
      ordered = ordered && (listed.empty() || *listed.rbegin() < speaker_id);
      listed.insert(speaker_id);
      if (check.package.speakers().find(speaker_id) == nullptr) {
        check.observation_finding(record.line,
                                  "voice observation record names a speaker that does not exist",
                                  id);
      }
    }
    if (!ordered) {
      check.observation_finding(record.line,
                                "voice observation record's speaker_ids are not in ID order", id);
    }
  }

  const auto status = json_string_field(value, "status");
  const bool embedded = status == kObservationEmbedded;
  if (!embedded && status != kObservationBelowMinimum) {
    return;  // The schema check reports an unknown status.
  }
  if (embedded != json_has_field(value, "embedding_ref")) {
    check.observation_finding(record.line,
                              "voice observation record's embedding_ref disagrees with its status",
                              id);
  }
  if (json_string_field(value, "source_audio_ref") != selection::kAnalysisAudioRef) {
    check.observation_finding(record.line,
                              "voice observation record's source is not the canonical analysis "
                              "audio",
                              id);
    return;
  }
  const auto timeline =
      check.package.names_voice_processor(value)
          ? check.package.timelines().confirmed(std::string{selection::kAnalysisAudioRef})
          : std::nullopt;
  if (!timeline.has_value()) {
    check.observation_finding(record.line,
                              "voice observation record's source has no timeline in the voice "
                              "processor record that the packaged audio confirms",
                              id);
    return;
  }
  const auto ranges_value = value.find("sampled_sample_ranges");
  const auto ranges = ranges_value != value.end() ? sample_ranges(*ranges_value) : std::nullopt;
  const auto count = json_integer_field(value, "sampled_sample_count");
  if (!ranges.has_value() || !count.has_value()) {
    return;  // The schema check reports malformed ranges or counts.
  }
  const auto start = json_integer_field(value, "start_us");
  const auto end = json_integer_field(value, "end_us");
  if (ranges->empty()) {
    // Diarization fed this observation nothing: it carries no interval.
    if (json_has_field(value, "start_us") || json_has_field(value, "end_us")) {
      check.observation_finding(record.line,
                                "voice observation record's interval is not the envelope of its "
                                "ranges",
                                id);
    }
  } else if (!start.has_value() || !end.has_value()) {
    check.observation_finding(record.line,
                              "voice observation record's interval is not the envelope of its "
                              "ranges",
                              id);
    return;
  }
  const auto defect = selection::check_voice_observation_evidence(
      {.sampled_ranges = *ranges,
       .sampled_sample_count = *count,
       .status = embedded ? selection::VoiceObservationStatus::embedded
                          : selection::VoiceObservationStatus::below_minimum,
       .start_us = start.value_or(0),
       .end_us = end.value_or(0)},
      *timeline, kPolicy.min_selected_speech_samples);
  if (defect != selection::VoiceObservationEvidenceDefect::none) {
    check.observation_finding(record.line, std::string{evidence_defect_cause(defect)}, id);
  }
}

}  // namespace

void check_observations(const VoiceCheck& check) {
  const auto& layer = check.package.observations();
  const auto path = entry_report_path(kVoiceObservationsEntry);
  if (!layer.present) {
    // Voice embedding writes the file whenever it runs, empty where
    // observations do not apply (RC2 §16.2.8 observation rule 5).
    if (check.category.state == EmbeddingCategoryState::enabled &&
        !check.package.speakers().records.empty()) {
      check.findings.add(kCodeEmbeddingRequiredCoverageMissing, path,
                         "voice observation records are absent", "");
    }
    return;
  }
  if (!layer.readable()) {
    check.findings.add(kCodeEmbeddingRecordInvalid, path,
                       "voice observation records cannot be read: " + layer.error, "");
    return;
  }
  check_schema(check, layer, kVoiceObservationsEntry, kVoiceObservationSchemaFile);
  if (check.package.evidence_kind() != selection::VoiceEvidenceKind::diarization_segments &&
      !layer.records.empty()) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, path,
                       "voice observation records exist outside ordinary diarization", "");
  }
  if (!check.package.transcript_completed() && !layer.records.empty()) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, path,
                       "voice observation records exist for a blocked transcript", "");
  }
  std::optional<std::string> previous;
  for (const auto& record : layer.records) {
    const auto id = json_string_field(record.value, "id");
    if (id.has_value() && previous.has_value() && !(*previous < *id)) {
      check.observation_finding(record.line, "voice observation records are not in ID order", *id);
    }
    if (id.has_value()) previous = id;
    check_observation(check, record);
  }
}

}  // namespace svp::validation::speaker_voice
