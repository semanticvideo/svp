#pragma once

// The package's speaker voice evidence as the speaker_voice category checks
// read it (RC2 §11.4, §16.2.8), and what those checks share.

#include "embedding_category_validation.hpp"
#include "embedding_finding_aggregator.hpp"
#include "embedding_source_layers.hpp"
#include "svp/audio/voice_selection/voice_evidence_kind.hpp"
#include "svp/audio/voice_selection/voice_sample_range.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace svp::validation::speaker_voice {

inline constexpr std::string_view kSpeakersEntry = "transcript/speakers.jsonl";
inline constexpr std::string_view kVoiceObservationsEntry =
    "transcript/speaker_voice_observations.jsonl";
inline constexpr std::string_view kProcessorsEntry = "provenance/processors.jsonl";
// The selection policy this validator replays (RC2 §16.2.8, policy version 1).
inline constexpr const svp::audio::voice_selection::SpeakerVoiceSelectionPolicy& kPolicy =
    svp::audio::voice_selection::kBoundedFinalSpeakerPcmV1;

// voice_embedding.status values (RC2 §11.4).
inline constexpr std::string_view kStatusEmbedded = "embedded";
inline constexpr std::string_view kStatusInsufficientSpeech = "insufficient_speech";
inline constexpr std::string_view kStatusOmittedByRequest = "omitted_by_request";
inline constexpr std::string_view kStatusDiarizationFallback = "diarization_fallback";
// Observation record status values (RC2 §16.2.8 observation rule 4).
inline constexpr std::string_view kObservationEmbedded = "embedded";
inline constexpr std::string_view kObservationBelowMinimum = "below_minimum";

// The record's field when it is an object, or nullptr.
[[nodiscard]] const nlohmann::json* object_field(const nlohmann::json& record,
                                                 std::string_view key);

// Integer half-open sample ranges as recorded, or nullopt when malformed.
[[nodiscard]] std::optional<std::vector<svp::audio::voice_selection::SampleRange>> sample_ranges(
    const nlohmann::json& value);

class VoicePackage {
 public:
  explicit VoicePackage(EmbeddingSourceLayers& layers);

  [[nodiscard]] const SourceLayer& speakers() const { return speakers_; }
  [[nodiscard]] const SourceLayer& observations() const { return observations_; }
  [[nodiscard]] const std::string& diarization_status() const { return diarization_status_; }
  // False for a blocked transcript, which carries no voice evidence (RC2
  // §16.2.3 rule 3).
  [[nodiscard]] bool transcript_completed() const { return transcript_completed_; }
  // Each microphone stream's analysis audio by canonical stream ID, from
  // media/audio/audio_absence.json; empty when the package does not map them.
  [[nodiscard]] const std::map<std::string, std::string>& microphone_stream_audio_refs() const {
    return microphone_stream_audio_refs_;
  }
  // The evidence the diarization mode supplies (RC2 §16.2.8 policy step 1),
  // or nullopt for a mode with none.
  [[nodiscard]] std::optional<svp::audio::voice_selection::VoiceEvidenceKind> evidence_kind() const;
  // The layer that evidence is in.
  [[nodiscard]] const SourceLayer& evidence_layer(
      svp::audio::voice_selection::VoiceEvidenceKind kind) const;

  // The records that identify the speaker selection policy (RC2 §16.2.8,
  // Provenance).
  [[nodiscard]] const std::vector<const JsonLineRecord*>& voice_processors() const {
    return voice_processors_;
  }
  // The voice processor record `owner`'s processor_id names, or nullptr.
  [[nodiscard]] const nlohmann::json* voice_processor(const nlohmann::json& owner) const;

  // The timeline the processor records for `source_audio_ref`, or nullopt.
  // Only a claim: compute nothing sized by it.
  [[nodiscard]] static std::optional<svp::audio::voice_selection::VoiceSampleTimeline> timeline(
      const nlohmann::json& processor, std::string_view source_audio_ref);
  // That timeline when the packaged audio confirms it, otherwise nullopt.
  [[nodiscard]] std::optional<svp::audio::voice_selection::VoiceSampleTimeline> confirmed_timeline(
      const nlohmann::json& processor, const std::string& source_audio_ref);

 private:
  EmbeddingSourceLayers& layers_;
  const SourceLayer& speakers_;
  const SourceLayer& observations_;
  const SourceLayer& processors_;
  std::string diarization_status_;
  bool transcript_completed_ = false;
  std::map<std::string, std::string> microphone_stream_audio_refs_;
  // By processor record and source, so each packaged WAV is opened once.
  std::map<std::pair<const nlohmann::json*, std::string>,
           std::optional<svp::audio::voice_selection::VoiceSampleTimeline>>
      confirmed_timelines_;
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

// Reports every record of `layer` that violates `schema_file`.
void check_schema(const VoiceCheck& check, const SourceLayer& layer, std::string_view entry,
                  std::string_view schema_file);

}  // namespace svp::validation::speaker_voice
