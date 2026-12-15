// Owned by Wave 2 area E (#223 speaker voice): one voice embedding run over a
// staged transcript. The steps live in speaker_voice/.
#include "svp/audio/speaker_voice_embedding.hpp"

#include "sherpa_diarization/private.hpp"
#include "speaker_voice/observation_evidence.hpp"
#include "speaker_voice/speaker_evidence.hpp"
#include "speaker_voice/staged_records.hpp"
#include "speaker_voice/voice_extractor.hpp"
#include "speaker_voice/voice_provenance.hpp"
#include "speaker_voice/voice_sources.hpp"
#include "svp/audio/voice_selection/speaker_voice_selection.hpp"
#include "svp/audio/voice_selection/voice_evidence_kind.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <optional>
#include <utility>

namespace svp::audio {
namespace {

namespace selection = voice_selection;
using namespace speaker_voice;

constexpr const selection::SpeakerVoiceSelectionPolicy& kPolicy =
    selection::kBoundedFinalSpeakerPcmV1;

// The diarization pipeline embeds an observation exactly where the voice
// minimum allows one (RC2 §16.2.8 policy table), so an observation it calls
// embedded always meets the observation minimum.
static_assert(sherpa_diarization_internal::kMinSpeakerEmbeddingSamples ==
              kPolicy.min_selected_speech_samples);
static_assert(sherpa_diarization_internal::kDiarizationSampleRate ==
              selection::kVoiceContractSampleRateHz);

// The evidence a package with speakers has; a diarization status with none
// cannot be evaluated.
selection::VoiceEvidenceKind required_evidence_kind(const std::string& diarization_status) {
  const auto kind = selection::voice_evidence_kind_of(diarization_status);
  if (!kind.has_value()) {
    throw SpeakerVoiceEmbeddingError(
        "speaker voice embedding cannot evaluate diarization status '" + diarization_status + "'");
  }
  return *kind;
}

// Every other speaker's evidence on the same waveform, for the overlap
// subtraction.
std::vector<selection::SampleRange> other_speaker_ranges(
    const std::vector<SpeakerEvidence>& evidence, const SpeakerEvidence& speaker) {
  std::vector<selection::SampleRange> others;
  for (const SpeakerEvidence& other : evidence) {
    if (other.speaker_id != speaker.speaker_id &&
        other.source_audio_ref == speaker.source_audio_ref) {
      others.insert(others.end(), other.ranges.begin(), other.ranges.end());
    }
  }
  return others;
}

}  // namespace

SpeakerVoiceEmbeddingRun run_speaker_voice_embedding(const SpeakerVoiceEmbeddingRequest& request) {
  SpeakerVoiceEmbeddingRun run;
  const StagedTranscript transcript = read_staged_transcript(request.staging_dir);
  const std::vector<nlohmann::json> speakers = read_records(request.staging_dir, kSpeakersEntry);
  std::map<std::string, SpeakerVoiceOutcome> outcomes;

  // Nothing to embed: a blocked transcript, whose observations name speakers
  // it does not carry (RC2 §16.2.3 rule 3), a package without speakers, or
  // the fabricated fallback speaker. The model is never consulted and there
  // is no processor record.
  const bool fallback = transcript.diarization_status == selection::kDiarizationFallbackStatus;
  if (!transcript.completed || speakers.empty() || fallback) {
    if (fallback) {
      for (const nlohmann::json& speaker : speakers) {
        outcomes[string_field(speaker, "id", kSpeakersEntry)].status =
            SpeakerVoiceOutcome::Status::diarization_fallback;
      }
      write_speaker_voice_outcomes(request.staging_dir, outcomes);
    }
    write_speaker_voice_observation_records(request.staging_dir, {});
    return run;
  }

  const selection::VoiceEvidenceKind kind = required_evidence_kind(transcript.diarization_status);
  VoiceExtractor extractor(request.model_cache_root, request.threads);
  run.model = extractor.identity();
  VoiceSources sources(request.staging_dir);

  const std::vector<SpeakerEvidence> evidence = speaker_evidence(request, kind, speakers, sources);
  for (std::size_t index = 0; index < evidence.size(); ++index) {
    const SpeakerEvidence& speaker = evidence[index];
    SpeakerVoiceOutcome& outcome = outcomes[speaker.speaker_id];
    outcome.status = SpeakerVoiceOutcome::Status::insufficient_speech;
    outcome.evidence_kind = std::string(selection::voice_evidence_kind_name(kind));
    if (speaker.speaker_id == selection::kUnassignedSpeakerId) {
      continue;
    }
    const VoiceSource& source = sources.at(speaker.source_audio_ref);
    const selection::SpeakerVoiceSelection selected = selection::select_speaker_voice_samples(
        speaker.ranges, other_speaker_ranges(evidence, speaker),
        source.timeline.analyzed_sample_count, kPolicy);
    outcome.source_audio_ref = speaker.source_audio_ref;
    outcome.eligible_sample_count = selected.eligible_sample_count;
    outcome.selected_sample_count = selected.selected_sample_count;
    outcome.selected_sample_ranges = selected.selected_ranges;
    if (!selected.meets_minimum) {
      continue;
    }
    outcome.status = SpeakerVoiceOutcome::Status::embedded;
    const std::optional<selection::MediaEnvelope> envelope =
        selection::media_envelope_of(selected.selected_ranges, source.timeline);
    run.vectors.push_back({.input_kind = std::string(kSpeakerVoiceInputKind),
                           .input_ref = speaker.speaker_id,
                           .source_order = index,
                           .start_us = envelope->start_us,
                           .end_us = envelope->end_us,
                           .vector = extractor.embed(
                               read_selected_samples(source, selected.selected_ranges))});
  }

  ObservationEvidence observations;
  if (kind == selection::VoiceEvidenceKind::diarization_segments &&
      request.observations != nullptr) {
    observations = observation_evidence(request, sources);
    for (SpeakerVoiceVector& vector : observations.vectors) {
      run.vectors.push_back(std::move(vector));
    }
  }

  write_speaker_voice_outcomes(request.staging_dir, outcomes);
  write_speaker_voice_observation_records(request.staging_dir, observations.records);
  run.processor_record =
      voice_processor_record(kind, sources, outcomes, observations.records, run.model);
  return run;
}

}  // namespace svp::audio
