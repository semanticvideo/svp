#include "speaker_voice/observation_evidence.hpp"

#include "speaker_voice/voice_extractor.hpp"
#include "svp/audio/voice_selection/voice_evidence_kind.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>

namespace svp::audio::speaker_voice {
namespace {

namespace selection = voice_selection;

// Every package speaker the observation's final tracks resolve to, in ID
// order.
std::vector<std::string> speakers_of(const DiarizationVoiceObservation& observation,
                                     const std::map<int32_t, std::string>& track_speaker_ids,
                                     const std::string& id) {
  std::set<std::string> speaker_ids;
  for (const int32_t track : observation.final_tracks) {
    const auto found = track_speaker_ids.find(track);
    if (found == track_speaker_ids.end()) {
      throw SpeakerVoiceEmbeddingError("voice observation " + id +
                                       " resolves to a track with no speaker");
    }
    speaker_ids.insert(found->second);
  }
  if (speaker_ids.empty()) {
    throw SpeakerVoiceEmbeddingError("voice observation " + id + " resolves to no speaker");
  }
  return {speaker_ids.begin(), speaker_ids.end()};
}

// Whether diarization embedded the observation; throws when it has no
// outcome a record can state.
bool is_embedded(const DiarizationVoiceObservation& observation, const std::string& id) {
  switch (observation.status) {
    case DiarizationEmbeddingStatus::embedded: return true;
    case DiarizationEmbeddingStatus::below_minimum: return false;
    case DiarizationEmbeddingStatus::extractor_failed:
      throw SpeakerVoiceEmbeddingError("the voice extractor failed on observation " + id);
    case DiarizationEmbeddingStatus::not_computed: break;
  }
  throw SpeakerVoiceEmbeddingError("diarization computed no embedding for observation " + id);
}

SpeakerVoiceObservationRecord observation_record(
    const DiarizationVoiceObservation& observation,
    const std::map<int32_t, std::string>& track_speaker_ids, const VoiceSource& analysis) {
  SpeakerVoiceObservationRecord record;
  record.source_unit = observation.source_unit;
  record.window_index = observation.window_index;
  record.observation_ordinal = observation.observation_ordinal;
  record.chunk_ordinal = observation.chunk_ordinal;
  const std::string id = speaker_voice_observation_id(record);
  record.speaker_ids = speakers_of(observation, track_speaker_ids, id);
  record.source_audio_ref = std::string(selection::kAnalysisAudioRef);
  record.sampled_ranges = observation.sampled_ranges;
  for (const DiarizationSampleRange& range : record.sampled_ranges) {
    record.sampled_sample_count += range.length();
  }
  if (!record.sampled_ranges.empty()) {
    const std::optional<selection::MediaEnvelope> envelope =
        selection::media_envelope_of(record.sampled_ranges, analysis.timeline);
    if (!envelope.has_value()) {
      throw SpeakerVoiceEmbeddingError("voice observation " + id + " has no media envelope");
    }
    record.has_interval = true;
    record.start_us = envelope->start_us;
    record.end_us = envelope->end_us;
  }
  record.embedded = is_embedded(observation, id);
  return record;
}

}  // namespace

ObservationEvidence observation_evidence(const SpeakerVoiceEmbeddingRequest& request,
                                         VoiceSources& sources) {
  struct Evaluated {
    std::string id;
    SpeakerVoiceObservationRecord record;
    std::vector<float> vector;
  };
  const VoiceSource& analysis = sources.at(std::string(selection::kAnalysisAudioRef));
  std::vector<Evaluated> evaluated;
  for (const DiarizationVoiceObservation& observation : *request.observations) {
    Evaluated entry;
    entry.record = observation_record(observation, request.track_speaker_ids, analysis);
    entry.id = speaker_voice_observation_id(entry.record);
    if (entry.record.embedded) {
      entry.vector = VoiceExtractor::checked_unit_vector(observation.embedding);
    }
    evaluated.push_back(std::move(entry));
  }
  std::stable_sort(evaluated.begin(), evaluated.end(),
                   [](const Evaluated& left, const Evaluated& right) { return left.id < right.id; });

  ObservationEvidence evidence;
  for (std::size_t position = 0; position < evaluated.size(); ++position) {
    Evaluated& entry = evaluated[position];
    if (entry.record.embedded) {
      evidence.vectors.push_back({.input_kind = std::string(kSpeakerVoiceObservationInputKind),
                                  .input_ref = std::move(entry.id),
                                  .source_order = position,
                                  .start_us = entry.record.start_us,
                                  .end_us = entry.record.end_us,
                                  .vector = std::move(entry.vector)});
    }
    evidence.records.push_back(std::move(entry.record));
  }
  return evidence;
}

}  // namespace svp::audio::speaker_voice
