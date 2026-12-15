// Owned by Wave 2 area E (#223 speaker voice).
#include "speaker_embedding_validation.hpp"

#include "embedding_coverage_activation.hpp"
#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"
#include "svp/audio/voice_selection/speaker_voice_selection.hpp"
#include "svp/audio/voice_selection/voice_observation_evidence.hpp"
#include "svp/audio/voice_selection/voice_sample_range.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <fstream>
#include <iomanip>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace svp::validation {
namespace {

namespace selection = svp::audio::voice_selection;
using svp::package::EmbeddingCoverageCategory;
using svp::package::EmbeddingInputKind;

constexpr std::string_view kTranscriptEntry = "transcript/transcript.json";
constexpr std::string_view kSpeakersEntry = "transcript/speakers.jsonl";
constexpr std::string_view kSpeakerSegmentsEntry = "transcript/speaker_segments.jsonl";
constexpr std::string_view kWordsEntry = "transcript/words.jsonl";
constexpr std::string_view kVoiceObservationsEntry = "transcript/speaker_voice_observations.jsonl";
constexpr std::string_view kProcessorsEntry = "provenance/processors.jsonl";
constexpr std::string_view kSpeakerSchemaFile = "speaker.schema.json";
constexpr std::string_view kVoiceObservationSchemaFile = "speaker-voice-observation.schema.json";
// Voice sets use modality voice (RC2 §16.2.8).
constexpr std::string_view kVoiceModality = "voice";
// The selection policy this validator replays (RC2 §16.2.8, policy version 1).
constexpr const selection::SpeakerVoiceSelectionPolicy& kPolicy =
    selection::kBoundedFinalSpeakerPcmV1;
// The ID digits of voice observation records (RC2 §16.2.8 observation rule 1).
constexpr int kObservationIndexDigits = 6;
constexpr int kObservationOrdinalDigits = 4;

// voice_embedding.status values (RC2 §11.4).
constexpr std::string_view kStatusEmbedded = "embedded";
constexpr std::string_view kStatusInsufficientSpeech = "insufficient_speech";
constexpr std::string_view kStatusOmittedByRequest = "omitted_by_request";
constexpr std::string_view kStatusDiarizationFallback = "diarization_fallback";
// Observation record status values (RC2 §16.2.8 observation rule 4).
constexpr std::string_view kObservationEmbedded = "embedded";
constexpr std::string_view kObservationBelowMinimum = "below_minimum";
constexpr std::string_view kWindowObservationUnit = "diarization_window_observation";
constexpr std::string_view kFallbackChunkUnit = "fallback_chunk_observation";

// transcript.json diarization.status values with voice evidence (RC2 §11.2).
constexpr std::string_view kDiarizationRan = "ran";
constexpr std::string_view kDiarizationDeclaredSingleSpeaker = "user_declared_single_speaker";
constexpr std::string_view kDiarizationMicrophone = "microphone_stream_assignment";
constexpr std::string_view kDiarizationFallback = "fallback_one_speaker";

// Fields an embedded speaker's voice_embedding carries (RC2 §11.4 rule 2);
// an insufficient one carries every one but the selection's location (rule 3).
constexpr std::string_view kEmbeddedVoiceFields[] = {
    "selection_policy_id",   "evidence_kind",          "source_audio_ref",
    "eligible_sample_count", "selected_sample_count", "selected_sample_ranges",
    "processor_id"};
constexpr std::string_view kInsufficientVoiceFields[] = {
    "selection_policy_id", "evidence_kind", "eligible_sample_count", "selected_sample_count",
    "processor_id"};

// The evidence kind a diarization mode supplies (RC2 §16.2.8 policy step 1),
// or nullopt for a mode with no voice evidence.
std::optional<std::string_view> evidence_kind_of(std::string_view diarization_status) {
  if (diarization_status == kDiarizationRan) return "diarization_segments";
  if (diarization_status == kDiarizationDeclaredSingleSpeaker) {
    return "declared_single_speaker_words";
  }
  if (diarization_status == kDiarizationMicrophone) return "microphone_stream_words";
  return std::nullopt;
}

nlohmann::json load_schema(const std::filesystem::path& path) {
  std::ifstream input(path);
  nlohmann::json schema = nlohmann::json::parse(input, nullptr, false);
  if (!input || schema.is_discarded() || !schema.is_object()) {
    throw std::runtime_error("cannot read " + path.filename().string());
  }
  return schema;
}

// Integer half-open sample ranges as recorded, or nullopt when malformed.
std::optional<std::vector<selection::SampleRange>> sample_ranges(const nlohmann::json& value) {
  if (!value.is_array()) return std::nullopt;
  std::vector<selection::SampleRange> ranges;
  for (const auto& pair : value) {
    if (!pair.is_array() || pair.size() != 2 || !pair[0].is_number_integer() ||
        !pair[1].is_number_integer()) {
      return std::nullopt;
    }
    ranges.push_back({.start = pair[0].get<std::int64_t>(), .end = pair[1].get<std::int64_t>()});
  }
  return ranges;
}

const nlohmann::json* object_field(const nlohmann::json& record, std::string_view key) {
  if (!record.is_object()) return nullptr;
  const auto found = record.find(std::string{key});
  return found != record.end() && found->is_object() ? &*found : nullptr;
}

std::string observation_id(const nlohmann::json& record) {
  std::ostringstream id;
  id << std::setfill('0') << "voiceobs_";
  if (json_string_field(record, "source_unit") == kFallbackChunkUnit) {
    id << 'c' << std::setw(kObservationIndexDigits)
       << json_integer_field(record, "chunk_ordinal").value_or(-1);
  } else {
    id << 'w' << std::setw(kObservationIndexDigits)
       << json_integer_field(record, "window_index").value_or(-1) << '_'
       << std::setw(kObservationOrdinalDigits)
       << json_integer_field(record, "observation_ordinal").value_or(-1);
  }
  return id.str();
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

// The package's voice evidence as the category checks read it.
class VoicePackage {
 public:
  explicit VoicePackage(EmbeddingSourceLayers& layers)
      : layers_(layers),
        speakers_(layers.layer(kSpeakersEntry, "id")),
        observations_(layers.layer(kVoiceObservationsEntry, "id")),
        processors_(layers.layer(kProcessorsEntry, "id")) {
    const auto transcript =
        read_json_from_package(layers.package_path(), std::string{kTranscriptEntry});
    if (transcript.has_value()) {
      if (const auto* diarization = object_field(transcript.value, "diarization")) {
        diarization_status_ = json_string_field(*diarization, "status").value_or("");
      }
    }
    for (const auto& record : processors_.records) {
      if (is_voice_processor(record.value)) {
        voice_processors_.push_back(&record);
      }
    }
  }

  [[nodiscard]] const SourceLayer& speakers() const { return speakers_; }
  [[nodiscard]] const SourceLayer& observations() const { return observations_; }
  [[nodiscard]] const std::string& diarization_status() const { return diarization_status_; }
  [[nodiscard]] const std::vector<const JsonLineRecord*>& voice_processors() const {
    return voice_processors_;
  }

  // A voice processor record identifies the speaker selection policy (RC2
  // §16.2.8, Provenance).
  [[nodiscard]] static bool is_voice_processor(const nlohmann::json& record) {
    const auto* policy = object_field(record, "selection_policy");
    return policy != nullptr && json_string_field(*policy, "id") == kPolicy.id;
  }

  // The voice processor record `processor_id` names, or nullptr.
  [[nodiscard]] const nlohmann::json* voice_processor(const nlohmann::json& owner) const {
    const auto id = json_string_field(owner, "processor_id");
    if (!id.has_value()) return nullptr;
    const auto* record = processors_.find(*id);
    return record != nullptr && is_voice_processor(record->value) ? &record->value : nullptr;
  }

  // The timeline the processor records for `source_audio_ref`, or nullopt.
  [[nodiscard]] static std::optional<selection::VoiceSampleTimeline> timeline(
      const nlohmann::json& processor, std::string_view source_audio_ref) {
    const auto found = processor.find("sources");
    if (found == processor.end() || !found->is_array()) return std::nullopt;
    for (const auto& source : *found) {
      if (json_string_field(source, "source_audio_ref") != source_audio_ref) continue;
      const auto rate = json_integer_field(source, "sample_rate_hz");
      const auto origin = json_integer_field(source, "media_time_origin_us");
      const auto analyzed = json_integer_field(source, "analyzed_sample_count");
      if (!rate || !origin || !analyzed || *analyzed < 0) return std::nullopt;
      return selection::VoiceSampleTimeline{
          .sample_rate_hz = *rate, .media_time_origin_us = *origin, .analyzed_sample_count = *analyzed};
    }
    return std::nullopt;
  }

  // The source a speaker's selection is on: its source_audio_ref, or the
  // processor's only source when the speaker names none.
  [[nodiscard]] static std::optional<std::string> speaker_source(const nlohmann::json& voice,
                                                                 const nlohmann::json& processor) {
    if (const auto ref = json_string_field(voice, "source_audio_ref")) return ref;
    const auto found = processor.find("sources");
    if (found == processor.end() || !found->is_array() || found->size() != 1) return std::nullopt;
    return json_string_field((*found)[0], "source_audio_ref");
  }

  // The voice evidence layer of the diarization mode (RC2 §16.2.8 step 1).
  [[nodiscard]] const SourceLayer& evidence_layer() const {
    return layers_.layer(diarization_status_ == kDiarizationRan ? kSpeakerSegmentsEntry
                                                                 : kWordsEntry,
                         "id");
  }

 private:
  EmbeddingSourceLayers& layers_;
  const SourceLayer& speakers_;
  const SourceLayer& observations_;
  const SourceLayer& processors_;
  std::string diarization_status_;
  std::vector<const JsonLineRecord*> voice_processors_;
};

// Shared state of one category check.
struct VoiceCheck {
  const EmbeddingCategoryCheck& category;
  VoicePackage& package;
  EmbeddingFindingAggregator& findings;

  void speaker_finding(std::string_view code, std::size_t line, std::string cause,
                       std::string subject) const {
    findings.add(code, record_report_path(kSpeakersEntry, line), std::move(cause),
                 std::move(subject));
  }
  void observation_finding(std::size_t line, std::string cause, std::string subject) const {
    findings.add(kCodeSpeakerVoiceEvidenceInvalid,
                 record_report_path(kVoiceObservationsEntry, line), std::move(cause),
                 std::move(subject));
  }
};

void check_schema(const VoiceCheck& check, const SourceLayer& layer, std::string_view entry,
                  std::string_view schema_file) {
  const auto schema = load_schema(check.category.schemas.schema_root / schema_file);
  for (const auto& record : layer.records) {
    for (const auto& issue : validate_json_schema_subset(record.value, schema)) {
      check.findings.add(kCodeEmbeddingRecordInvalid, record_report_path(entry, record.line),
                         "record violates " + std::string{schema_file} + " at " + issue.path +
                             ": " + issue.message,
                         json_string_field(record.value, "id").value_or(""));
    }
  }
}

// --- Speakers -------------------------------------------------------------

// Every speaker's evidence intervals in media time, by speaker ID (RC2
// §16.2.8 policy step 1). nullopt when the evidence layer cannot be read.
struct SpeakerEvidenceInterval {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};
using SpeakerEvidenceIntervals = std::map<std::string, std::vector<SpeakerEvidenceInterval>>;

std::optional<SpeakerEvidenceIntervals> speaker_evidence(const VoiceCheck& check) {
  const auto& layer = check.package.evidence_layer();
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
  if (package.diarization_status() != kDiarizationMicrophone) return std::string{};
  const auto* voice = object_field(speaker, "voice_embedding");
  return voice != nullptr ? json_string_field(*voice, "source_audio_ref") : std::nullopt;
}

// Replays bounded_final_speaker_pcm_v1 for one speaker and compares the
// recorded result (RC2 §16.2.8 steps 1 to 4, §11.4 rules 2 and 3).
void replay_speaker_selection(const VoiceCheck& check, const JsonLineRecord& speaker,
                              const nlohmann::json& voice, const nlohmann::json& processor,
                              const SpeakerEvidenceIntervals& evidence) {
  const auto id = json_string_field(speaker.value, "id").value_or("");
  const auto source = VoicePackage::speaker_source(voice, processor);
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
                               : diarization == kDiarizationFallback;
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
  const auto expected_kind = evidence_kind_of(diarization);
  if (!expected_kind.has_value() || json_string_field(*voice, "evidence_kind") != *expected_kind) {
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

// --- Observation records ----------------------------------------------------

void check_observation(const VoiceCheck& check, const JsonLineRecord& record) {
  const auto& value = record.value;
  const auto id = json_string_field(value, "id").value_or("");
  const auto unit = json_string_field(value, "source_unit");
  const bool windowed = unit == kWindowObservationUnit;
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
  const auto* processor = check.package.voice_processor(value);
  const auto source = json_string_field(value, "source_audio_ref");
  const auto timeline = processor != nullptr && source.has_value()
                            ? VoicePackage::timeline(*processor, *source)
                            : std::nullopt;
  if (!timeline.has_value()) {
    check.observation_finding(record.line,
                              "voice observation record's source has no timeline in a voice "
                              "processor record",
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
  if (check.package.diarization_status() != kDiarizationRan && !layer.records.empty()) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, path,
                       "voice observation records exist outside ordinary diarization", "");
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

// --- Voice provenance -------------------------------------------------------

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

// The voice processor record: its effective bounds, timeline and counts (RC2
// §16.2.8, Provenance; observation rule 7, last check).
void check_voice_processor(const VoiceCheck& check) {
  const auto& processors = check.package.voice_processors();
  const auto path = entry_report_path(kProcessorsEntry);
  // A legacy package records no voice processor, and one without speakers or
  // observation records has no voice evidence for one to describe.
  const bool has_evidence = !check.package.speakers().records.empty() ||
                            !check.package.observations().records.empty();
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
  const auto sources = processor.find("sources");
  bool sources_valid = sources != processor.end() && sources->is_array();
  if (sources_valid) {
    for (const auto& source : *sources) {
      const auto ref = json_string_field(source, "source_audio_ref");
      const auto timeline = ref.has_value() ? VoicePackage::timeline(processor, *ref) : std::nullopt;
      sources_valid = sources_valid && timeline.has_value() &&
                      timeline->sample_rate_hz == selection::kVoiceContractSampleRateHz;
    }
  }
  if (!sources_valid) {
    check.findings.add(kCodeSpeakerVoiceEvidenceInvalid, record_path,
                       "voice processor record's sources are not contract timelines", subject);
  }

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
  const bool observations_apply = check.package.diarization_status() == kDiarizationRan;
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

// --- Recorded omission ------------------------------------------------------

// RC2 §16.2.8, Recorded omission. Rows, owning references and the
// observation file are the shared omission check's.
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

void check_category(const EmbeddingCategoryCheck& category) {
  const bool omitted = category.state == EmbeddingCategoryState::omitted_by_request;
  const bool required =
      category.state == EmbeddingCategoryState::enabled ||
      (category.state == EmbeddingCategoryState::absent &&
       built_embedding_coverage_activation().active(EmbeddingCoverageCategory::speaker_voice));
  if (!omitted && !required) {
    return;
  }
  VoicePackage package(category.layers);
  EmbeddingFindingAggregator findings;
  const VoiceCheck check{.category = category, .package = package, .findings = findings};
  if (package.speakers().readable()) {
    check_schema(check, package.speakers(), kSpeakersEntry, kSpeakerSchemaFile);
  }
  if (omitted) {
    check_omission(check);
  } else {
    const auto evidence = speaker_evidence(check);
    for (const auto& speaker : package.speakers().records) {
      check_speaker(check, speaker, evidence);
    }
    check_observations(check);
    check_voice_processor(check);
  }
  findings.flush(category.report, category.registry);
}

// --- Expected sources and rows ----------------------------------------------

ExpectedEmbeddingSources speaker_voice_sources(EmbeddingCoverageContext& context) {
  std::optional<std::string> cause;
  if (!completed_transcript_words(context, cause).has_value()) {
    return unestablished_embedding_sources(*cause);
  }
  const auto* speakers = required_source_layer(context, kSpeakersEntry, "id", cause);
  if (speakers == nullptr) {
    return unestablished_embedding_sources(*cause);
  }
  ExpectedEmbeddingSources expected;
  for (const auto& speaker : speakers->records) {
    const auto id = json_string_field(speaker.value, "id");
    const auto* voice = object_field(speaker.value, "voice_embedding");
    if (id.has_value() &&
        (voice == nullptr || json_string_field(*voice, "status") == kStatusEmbedded)) {
      expected.sources.push_back({EmbeddingInputKind::speaker_voice, *id});
    }
  }
  const auto& observations = context.layers.layer(kVoiceObservationsEntry, "id");
  for (const auto& record : observations.records) {
    const auto id = json_string_field(record.value, "id");
    if (id.has_value() && json_string_field(record.value, "status") == kObservationEmbedded) {
      expected.sources.push_back({EmbeddingInputKind::speaker_voice_observation, *id});
    }
  }
  return expected;
}

// A speaker row's interval is the envelope of the selected samples; an
// observation row's is its record's (RC2 §16.2.2, §16.2.8).
void check_row(const EmbeddingRowCheck& check) {
  if (check.row.kind == EmbeddingInputKind::speaker_voice_observation) {
    if (!same_embedding_interval(check.row, check.source)) {
      check.reference.unresolved("row interval differs from its source record's interval");
    }
    return;
  }
  const auto* voice = object_field(check.source, "voice_embedding");
  if (voice == nullptr || json_string_field(*voice, "status") != kStatusEmbedded) {
    return;  // Coverage validation reports a row without an embedded speaker.
  }
  const auto& processors = check.layers.layer(kProcessorsEntry, "id");
  const auto processor_id = json_string_field(*voice, "processor_id");
  const auto* processor = processor_id.has_value() ? processors.find(*processor_id) : nullptr;
  const auto source = json_string_field(*voice, "source_audio_ref");
  const auto ranges_value = voice->find("selected_sample_ranges");
  if (processor == nullptr || !source.has_value() || ranges_value == voice->end()) {
    return;  // The category check reports incomplete voice evidence.
  }
  const auto timeline = VoicePackage::timeline(processor->value, *source);
  const auto ranges = sample_ranges(*ranges_value);
  if (!timeline.has_value() || !ranges.has_value()) {
    return;
  }
  const auto envelope = selection::media_envelope_of(*ranges, *timeline);
  if (!envelope.has_value() || check.row.start_us != envelope->start_us ||
      check.row.end_us != envelope->end_us) {
    check.reference.unresolved("row interval is not the envelope of the speaker's selected samples");
  }
}

}  // namespace

EmbeddingCategoryValidation speaker_embedding_validation() {
  return {.category = EmbeddingCoverageCategory::speaker_voice,
          .enumerator = speaker_voice_sources,
          .check_row = check_row,
          .check_category = check_category,
          .own_records_entry = kVoiceObservationsEntry};
}

}  // namespace svp::validation
