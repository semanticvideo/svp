#include "speaker_voice/speaker_check.hpp"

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

// Every speaker's evidence intervals in media time, by speaker ID (RC2
// §16.2.8 policy step 1). nullopt when the evidence layer cannot be read.
struct SpeakerEvidenceInterval {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};
using SpeakerEvidenceIntervals = std::map<std::string, std::vector<SpeakerEvidenceInterval>>;

std::optional<SpeakerEvidenceIntervals> speaker_evidence(const VoiceCheck& check) {
  const auto kind = check.package.evidence_kind();
  if (!kind.has_value()) return std::nullopt;
  const auto& layer = check.package.evidence_layer(*kind);
  if (!layer.readable()) return std::nullopt;
  SpeakerEvidenceIntervals intervals;
  for (const auto& record : layer.records) {
    const auto speaker = json_string_field(record.value, "speaker_id");
    if (!speaker.has_value() || check.package.speakers().find(*speaker) == nullptr) continue;
    const auto start = json_integer_field(record.value, "start_us");
    const auto end = json_integer_field(record.value, "end_us");
    if (!start.has_value() || !end.has_value()) return std::nullopt;
    intervals[*speaker].push_back({.start_us = *start, .end_us = *end});
  }
  return intervals;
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

// The speaker's waveform for the overlap subtraction: in microphone mode its
// recorded source, otherwise the one analysis waveform every speaker shares.
std::optional<std::string> overlap_source(const VoicePackage& package, const nlohmann::json& speaker) {
  if (package.evidence_kind() != selection::VoiceEvidenceKind::microphone_stream_words) {
    return std::string{};
  }
  const auto* voice = object_field(speaker, "voice_embedding");
  return voice != nullptr ? json_string_field(*voice, "source_audio_ref") : std::nullopt;
}

// The source a speaker's selection is on: its source_audio_ref, or the
// processor's only source when the speaker names none.
std::optional<std::string> speaker_source(const nlohmann::json& voice,
                                          const nlohmann::json& processor) {
  if (const auto ref = json_string_field(voice, "source_audio_ref")) return ref;
  const auto found = processor.find("sources");
  if (found == processor.end() || !found->is_array() || found->size() != 1) return std::nullopt;
  return json_string_field((*found)[0], "source_audio_ref");
}

// Replays bounded_final_speaker_pcm_v1 for one speaker and compares the
// recorded result (RC2 §16.2.8 steps 1 to 4, §11.4 rules 2 and 3).
void replay_speaker_selection(const VoiceCheck& check, const JsonLineRecord& speaker,
                              const nlohmann::json& voice, const nlohmann::json& processor,
                              const SpeakerEvidenceIntervals& evidence) {
  const auto id = json_string_field(speaker.value, "id").value_or("");
  const auto source = speaker_source(voice, processor);
  const auto timeline =
      source.has_value() ? VoicePackage::timeline(processor, *source) : std::nullopt;
  if (!timeline.has_value()) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice source has no timeline in the voice processor record", id);
    return;
  }
  const auto own_waveform = overlap_source(check.package, speaker.value);
  std::vector<selection::SampleRange> own;
  std::vector<selection::SampleRange> others;
  for (const auto& other : check.package.speakers().records) {
    const auto other_id = json_string_field(other.value, "id");
    const auto found = other_id.has_value() ? evidence.find(*other_id) : evidence.end();
    if (found == evidence.end()) continue;
    auto ranges = evidence_ranges(found->second, *timeline);
    if (*other_id == id) {
      own = std::move(ranges);
    } else if (own_waveform.has_value() && overlap_source(check.package, other.value) == own_waveform) {
      others.insert(others.end(), ranges.begin(), ranges.end());
    }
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

// One speaker's voice_embedding against its status rules (RC2 §11.4 rules 1
// to 5) and, for an evaluated speaker, the replayed selection.
void check_speaker(const VoiceCheck& check, const JsonLineRecord& speaker,
                   const std::optional<SpeakerEvidenceIntervals>& evidence) {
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
  if (!evidence.has_value()) {
    check.speaker_finding(kCodeSpeakerVoiceEvidenceInvalid, speaker.line,
                          "speaker voice evidence records cannot be read for the replay", id);
    return;
  }
  replay_speaker_selection(check, speaker, *voice, *processor, *evidence);
}

}  // namespace

void check_speakers(const VoiceCheck& check) {
  const auto evidence = speaker_evidence(check);
  for (const auto& speaker : check.package.speakers().records) {
    check_speaker(check, speaker, evidence);
  }
}

}  // namespace svp::validation::speaker_voice
