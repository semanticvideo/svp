#include "speaker_voice/speaker_check.hpp"

#include "speaker_voice/speaker_source.hpp"
#include "svp/audio/voice_selection/speaker_voice_selection.hpp"

#include <cstdint>
#include <map>
#include <span>
#include <utility>

namespace svp::validation::speaker_voice {
namespace {

namespace selection = svp::audio::voice_selection;

// Fields an embedded speaker's voice_embedding carries (RC2 §11.4 rule 2);
// an insufficient one carries every one but the selection's location (rule 3).
constexpr std::string_view kEmbeddedVoiceFields[] = {
    "selection_policy_id",   "evidence_kind",          "source_audio_ref",
    "eligible_sample_count", "selected_sample_count", "selected_sample_ranges",
    "processor_id"};
constexpr std::string_view kInsufficientVoiceFields[] = {
    "selection_policy_id", "evidence_kind", "eligible_sample_count", "selected_sample_count",
    "processor_id"};

struct SpeakerEvidenceInterval {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

// One speaker's evidence in media time and the analysis audio it is on.
struct SpeakerEvidence {
  std::vector<SpeakerEvidenceInterval> intervals;
  std::optional<std::string> source_audio_ref;
};
using SpeakersEvidence = std::map<std::string, SpeakerEvidence>;

// Every speaker's evidence by speaker ID (RC2 §16.2.8 policy step 1).
// speaker_unknown is not one person and supplies none. nullopt when the
// evidence layer cannot be read.
std::optional<SpeakersEvidence> speakers_evidence(const VoiceCheck& check) {
  const auto kind = check.package.evidence_kind();
  if (!kind.has_value()) return std::nullopt;
  const auto& layer = check.package.evidence_layer(*kind);
  if (!layer.readable()) return std::nullopt;
  SpeakersEvidence evidence;
  for (const auto& speaker : check.package.speakers().records) {
    const auto id = json_string_field(speaker.value, "id");
    if (!id.has_value() || *id == selection::kUnassignedSpeakerId) continue;
    evidence[*id].source_audio_ref =
        speaker_voice_source(check.package, speaker.value).source_audio_ref;
  }
  for (const auto& record : layer.records) {
    const auto speaker = json_string_field(record.value, "speaker_id");
    const auto owner = speaker.has_value() ? evidence.find(*speaker) : evidence.end();
    if (owner == evidence.end()) continue;
    const auto start = json_integer_field(record.value, "start_us");
    const auto end = json_integer_field(record.value, "end_us");
    if (!start.has_value() || !end.has_value()) return std::nullopt;
    owner->second.intervals.push_back({.start_us = *start, .end_us = *end});
  }
  return evidence;
}

std::vector<selection::SampleRange> evidence_ranges(
    const std::vector<SpeakerEvidenceInterval>& intervals,
    const selection::VoiceSampleTimeline& timeline) {
  std::vector<selection::SampleRange> ranges;
  for (const auto& interval : intervals) {
    if (const auto range =
            selection::sample_range_inside(interval.start_us, interval.end_us, timeline)) {
      ranges.push_back(*range);
    }
  }
  return ranges;
}

// Whether two speakers are on one waveform, so that their shared time is
// overlap: in microphone mode only on the same stream's audio, otherwise
// always, on the one analysis waveform.
bool share_waveform(const VoicePackage& package, const SpeakerEvidence& first,
                    const SpeakerEvidence& second) {
  return package.evidence_kind() != selection::VoiceEvidenceKind::microphone_stream_words ||
         (first.source_audio_ref.has_value() && first.source_audio_ref == second.source_audio_ref);
}

// Replays bounded_final_speaker_pcm_v1 for one speaker and compares the
// recorded result (RC2 §16.2.8 steps 1 to 4, §11.4 rules 2 and 3).
void replay_speaker_selection(const VoiceCheck& check, const JsonLineRecord& speaker,
                              const nlohmann::json& voice, const nlohmann::json& processor,
                              const SpeakersEvidence& evidence) {
  const auto id = json_string_field(speaker.value, "id").value_or("");
  const auto source = speaker_voice_source(check.package, speaker.value);
  if (!source.defect.empty()) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          std::string{source.defect}, id);
    return;
  }
  if (!source.source_audio_ref.has_value()) {
    return;  // An insufficient_speech row need not name its source.
  }
  const auto timeline = check.package.confirmed_timeline(processor, *source.source_audio_ref);
  if (!timeline.has_value()) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice source has no timeline in the voice processor record "
                          "that the packaged audio confirms",
                          id);
    return;
  }
  const auto speaker_evidence = evidence.find(id);
  if (speaker_evidence == evidence.end()) return;
  const auto own = evidence_ranges(speaker_evidence->second.intervals, *timeline);
  std::vector<selection::SampleRange> others;
  for (const auto& [other_id, other] : evidence) {
    if (other_id == id || !share_waveform(check.package, speaker_evidence->second, other)) {
      continue;
    }
    const auto ranges = evidence_ranges(other.intervals, *timeline);
    others.insert(others.end(), ranges.begin(), ranges.end());
  }
  const auto replayed = selection::select_speaker_voice_samples(
      own, others, timeline->analyzed_sample_count, kPolicy);

  const auto status = json_string_field(voice, "status");
  const bool embedded = status == kStatusEmbedded;
  if (embedded != replayed.meets_minimum) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice status contradicts the replayed selection", id);
  }
  if (json_integer_field(voice, "eligible_sample_count") != replayed.eligible_sample_count ||
      json_integer_field(voice, "selected_sample_count") != replayed.selected_sample_count) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice sample counts differ from the replayed selection", id);
  }
  const auto recorded = voice.find("selected_sample_ranges");
  if (recorded != voice.end() && sample_ranges(*recorded) != replayed.selected_ranges) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice selected ranges differ from the replayed selection", id);
  }
}

// speaker_unknown collects words no diarized speaker could be given, so it
// has no voice evidence and no vector (RC2 §11.4).
void check_unassigned_speaker(const VoiceCheck& check, const JsonLineRecord& speaker,
                              const nlohmann::json& voice) {
  const auto ranges = voice.find("selected_sample_ranges");
  if (json_string_field(voice, "status") != kStatusInsufficientSpeech ||
      json_integer_field(voice, "eligible_sample_count") != 0 ||
      json_integer_field(voice, "selected_sample_count") != 0 ||
      (ranges != voice.end() && !ranges->empty())) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker_unknown is not one person but records voice evidence",
                          std::string{selection::kUnassignedSpeakerId});
  }
}

// One speaker's voice_embedding against its status rules (RC2 §11.4 rules 1
// to 5) and, for an evaluated speaker, the replayed selection.
void check_speaker(const VoiceCheck& check, const JsonLineRecord& speaker,
                   const std::optional<SpeakersEvidence>& evidence) {
  const auto id = json_string_field(speaker.value, "id").value_or("");
  const auto* voice = object_field(speaker.value, "voice_embedding");
  if (voice == nullptr) {
    // A legacy package's speaker without voice_embedding is missing voice
    // coverage (RC2 §16.2.9), which coverage validation reports.
    if (check.category.state == EmbeddingCategoryState::enabled) {
      check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                            "speaker has no voice_embedding while speaker_voice is listed", id);
    }
    return;
  }
  const auto status = json_string_field(*voice, "status").value_or("");
  const bool has_ref = json_has_field(speaker.value, "embedding_ref");
  const auto& diarization = check.package.diarization_status();

  if (status == kStatusOmittedByRequest || status == kStatusDiarizationFallback) {
    const bool permitted = status == kStatusOmittedByRequest
                               ? check.category.state == EmbeddingCategoryState::omitted_by_request
                               : diarization == selection::kDiarizationFallbackStatus;
    if (!permitted) {
      check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                            "speaker voice status is not permitted for the diarization mode or "
                            "coverage record",
                            id);
    }
    if (has_ref || voice->size() != 1) {
      check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                            "speaker voice status carries a reference or evidence fields", id);
    }
    return;
  }
  if (status != kStatusEmbedded && status != kStatusInsufficientSpeech) {
    return;  // The schema check reports an unknown status.
  }

  const bool embedded = status == kStatusEmbedded;
  bool complete = embedded == has_ref;
  for (const auto field : embedded ? std::span<const std::string_view>{kEmbeddedVoiceFields}
                                   : std::span<const std::string_view>{kInsufficientVoiceFields}) {
    complete = complete && json_has_field(*voice, field);
  }
  if (!complete) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice_embedding lacks the reference or fields its status requires",
                          id);
    return;
  }
  const auto expected_kind = check.package.evidence_kind();
  if (!expected_kind.has_value() || json_string_field(*voice, "evidence_kind") !=
                                        selection::voice_evidence_kind_name(*expected_kind)) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice status is not permitted for the diarization mode or "
                          "coverage record",
                          id);
    return;
  }
  if (json_string_field(*voice, "selection_policy_id") != kPolicy.id) {
    return;  // The schema check reports an unknown selection policy.
  }
  const auto* processor = check.package.voice_processor(*voice);
  if (processor == nullptr) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice_embedding names no voice processor record", id);
    return;
  }
  if (id == selection::kUnassignedSpeakerId) {
    check_unassigned_speaker(check, speaker, *voice);
    return;
  }
  if (!evidence.has_value()) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice evidence records cannot be read for the replay", id);
    return;
  }
  replay_speaker_selection(check, speaker, *voice, *processor, *evidence);
}

}  // namespace

void check_speakers(const VoiceCheck& check) {
  const auto evidence = speakers_evidence(check);
  for (const auto& speaker : check.package.speakers().records) {
    check_speaker(check, speaker, evidence);
  }
}

}  // namespace svp::validation::speaker_voice
