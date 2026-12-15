#include "speaker_voice/voice_provenance.hpp"

#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <algorithm>
#include <cstddef>

namespace svp::audio::speaker_voice {
namespace {

namespace selection = voice_selection;

constexpr const selection::SpeakerVoiceSelectionPolicy& kPolicy =
    selection::kBoundedFinalSpeakerPcmV1;

nlohmann::json selection_policy_json() {
  return {{"id", kPolicy.id},
          {"min_span_samples", kPolicy.min_span_samples},
          {"min_selected_speech_samples", kPolicy.min_selected_speech_samples},
          {"max_file_samples", kPolicy.max_file_samples},
          {"max_samples_per_window_visit", kPolicy.max_samples_per_window_visit},
          {"window_grid_samples", kPolicy.window_grid_samples},
          {"selection_order",
           "populated windows by sample start; spans by descending sample count, then "
           "ascending start and end; repeated passes taking at most "
           "max_samples_per_window_visit per window"}};
}

std::size_t count_of(const std::map<std::string, SpeakerVoiceOutcome>& outcomes,
                     SpeakerVoiceOutcome::Status status) {
  return static_cast<std::size_t>(
      std::count_if(outcomes.begin(), outcomes.end(),
                    [status](const auto& outcome) { return outcome.second.status == status; }));
}

}  // namespace

nlohmann::json voice_processor_record(
    selection::VoiceEvidenceKind evidence, const VoiceSources& sources,
    const std::map<std::string, SpeakerVoiceOutcome>& outcomes,
    const std::vector<SpeakerVoiceObservationRecord>& observations,
    const SpeakerVoiceModelIdentity& model) {
  using Status = SpeakerVoiceOutcome::Status;
  const bool observations_apply = evidence == selection::VoiceEvidenceKind::diarization_segments;
  const auto embedded_observations = static_cast<std::size_t>(
      std::count_if(observations.begin(), observations.end(),
                    [](const SpeakerVoiceObservationRecord& record) { return record.embedded; }));
  nlohmann::json record = {
      {"id", kVoiceEmbeddingProcessorId},
      {"name", "SVP speaker voice embedding"},
      {"version", "1"},
      {"runtime", "sherpa-onnx"},
      {"execution_provider", "cpu"},
      {"preprocessing_id", kVoicePreprocessingId},
      {"dimension", kVoiceEmbeddingDimension},
      {"selection_policy", selection_policy_json()},
      {"sources", sources.provenance()},
      {"input_refs", nlohmann::json::array(
                         {kSpeakersEntry, selection::voice_evidence_entry(evidence)})},
      {"output_refs", nlohmann::json::array({kSpeakersEntry, kSpeakerVoiceObservationsEntry})},
      {"speaker_counts",
       {{"covered", outcomes.size()},
        {"embedded", count_of(outcomes, Status::embedded)},
        {"insufficient_speech", count_of(outcomes, Status::insufficient_speech)},
        {"diarization_fallback", 0}}},
      {"observation_coverage", observations_apply ? "evaluated" : "not_applicable"},
      {"observation_counts",
       {{"covered", observations.size()},
        {"embedded", embedded_observations},
        {"below_minimum", observations.size() - embedded_observations}}},
      {"model_id", model.model_id},
      {"model_bundle_id", model.model_bundle_id},
      {"model_blake3", model.model_blake3},
      {"model_file_blake3", model.model_file_blake3},
      {"completed", true},
  };
  if (observations_apply) {
    record["observation_selection_id"] = selection::kDiarizationObservationSamplesV1;
  }
  return record;
}

}  // namespace svp::audio::speaker_voice
