#include "speaker_voice/processor_check.hpp"

#include "speaker_voice/processor_model_check.hpp"
#include "speaker_voice/speaker_source.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

struct VoiceStatusCounts {
  std::int64_t covered = 0;
  std::int64_t embedded = 0;
  std::int64_t insufficient_speech = 0;
  std::int64_t diarization_fallback = 0;
  std::int64_t observations = 0;
  std::int64_t observations_embedded = 0;
  std::int64_t observations_below_minimum = 0;
};

VoiceStatusCounts status_counts(const VoicePackage& package) {
  VoiceStatusCounts counts;
  for (const auto& speaker : package.speakers().records) {
    const auto* voice = object_field(speaker.value, "voice_embedding");
    const auto status = voice != nullptr ? json_string_field(*voice, "status") : std::nullopt;
    counts.embedded += status == kStatusEmbedded ? 1 : 0;
    counts.insufficient_speech += status == kStatusInsufficientSpeech ? 1 : 0;
    counts.diarization_fallback += status == kStatusDiarizationFallback ? 1 : 0;
  }
  counts.covered = counts.embedded + counts.insufficient_speech + counts.diarization_fallback;
  for (const auto& record : package.observations().records) {
    const auto status = json_string_field(record.value, "status");
    ++counts.observations;
    counts.observations_embedded += status == kObservationEmbedded ? 1 : 0;
    counts.observations_below_minimum += status == kObservationBelowMinimum ? 1 : 0;
  }
  return counts;
}

bool counts_equal(const nlohmann::json& processor, std::string_view object,
                  const std::vector<std::pair<std::string_view, std::int64_t>>& expected) {
  const auto* counts = object_field(processor, object);
  if (counts == nullptr) return false;
  for (const auto& [key, value] : expected) {
    if (json_integer_field(*counts, key) != value) return false;
  }
  return true;
}

// The record's sources are the audio the voice evidence is on, each listed
// once with a timeline the packaged audio confirms (RC2 §16.2.8, Provenance).
void check_sources(const VoiceCheck& check, const std::string& path, const std::string& subject) {
  const auto finding = [&](std::string cause) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, path, std::move(cause), subject);
  };
  auto& timelines = check.package.timelines();
  if (timelines.repeated()) {
    finding("voice processor record lists a source more than once");
  }
  const auto expected = voice_waveform_refs(check.package);
  if (!std::includes(expected.begin(), expected.end(), timelines.refs().begin(),
                     timelines.refs().end())) {
    finding("voice processor record lists a source that is not the package's analysis audio for "
            "voice evidence");
    return;
  }
  if (!timelines.named() ||
      !std::all_of(timelines.refs().begin(), timelines.refs().end(),
                   [&](const std::string& ref) { return timelines.confirmed(ref).has_value(); })) {
    finding("voice processor record's sources are not timelines the packaged audio confirms");
  }
}

}  // namespace

void check_voice_processor(const VoiceCheck& check) {
  const auto& processors = check.package.voice_processors();
  const auto path = entry_report_path(kProcessorsEntry);
  // A legacy package records no voice processor. Neither does one in which
  // voice embedding had nothing to run on: a blocked transcript, no speakers,
  // or the diarization fallback's fabricated speaker.
  const bool has_evidence = check.package.transcript_completed() &&
                            check.package.evidence_kind().has_value() &&
                            !check.package.speakers().records.empty();
  if (processors.empty() &&
      (check.category.state != EmbeddingCategoryState::enabled || !has_evidence)) {
    return;
  }
  if (processors.size() != 1) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, path,
                       "the package needs exactly one voice processor record", "");
    return;
  }
  const auto& record = *processors.front();
  const auto& processor = record.value;
  const auto record_path = record_report_path(kProcessorsEntry, record.line);
  const auto subject = json_string_field(processor, "id").value_or("");

  const auto* policy = object_field(processor, "selection_policy");
  if (json_integer_field(*policy, "min_span_samples") != kPolicy.min_span_samples ||
      json_integer_field(*policy, "min_selected_speech_samples") !=
          kPolicy.min_selected_speech_samples ||
      json_integer_field(*policy, "max_file_samples") != kPolicy.max_file_samples ||
      json_integer_field(*policy, "max_samples_per_window_visit") !=
          kPolicy.max_samples_per_window_visit ||
      json_integer_field(*policy, "window_grid_samples") != kPolicy.window_grid_samples ||
      !json_string_field(*policy, "selection_order").has_value()) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, record_path,
                       "voice processor record's bounds differ from its selection policy",
                       subject);
  }
  check_processor_model(check, record);
  check_sources(check, record_path, subject);

  const auto counts = status_counts(check.package);
  if (!counts_equal(processor, "speaker_counts",
                    {{"covered", counts.covered},
                     {"embedded", counts.embedded},
                     {"insufficient_speech", counts.insufficient_speech},
                     {"diarization_fallback", counts.diarization_fallback}})) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, record_path,
                       "voice processor record's speaker counts differ from the speaker records",
                       subject);
  }
  if (!counts_equal(processor, "observation_counts",
                    {{"covered", counts.observations},
                     {"embedded", counts.observations_embedded},
                     {"below_minimum", counts.observations_below_minimum}})) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, record_path,
                       "voice processor record's observation counts differ from the observation "
                       "records",
                       subject);
  }
  const bool observations_apply =
      check.package.evidence_kind() == selection::VoiceEvidenceKind::diarization_segments;
  const auto coverage = json_string_field(processor, "observation_coverage");
  const auto selection_id = json_string_field(processor, "observation_selection_id");
  if (coverage != (observations_apply ? "evaluated" : "not_applicable") ||
      (counts.observations > 0 && selection_id != selection::kDiarizationObservationSamplesV1)) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, record_path,
                       "voice processor record's observation coverage disagrees with the "
                       "diarization mode",
                       subject);
  }
}

}  // namespace svp::validation::speaker_voice
