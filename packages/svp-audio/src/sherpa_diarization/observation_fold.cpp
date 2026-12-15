#include "observation_fold.hpp"

#include "piece_speakers.hpp"

#include "svp/core/memory_diagnostics.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace svp::audio::sherpa_diarization_internal {
namespace {

SpeakerObservation observation_of(const DiarizationPieceSpeaker& speaker, std::size_t window_index,
                                  std::size_t ordinal, std::int32_t embedding_dim) {
  if (speaker.segments.empty()) {
    throw std::invalid_argument("diarization window " + std::to_string(window_index) +
                                " has a speaker who says nothing");
  }
  const auto dimension = static_cast<std::size_t>(embedding_dim);
  if ((speaker.voice.status == DiarizationEmbeddingStatus::embedded &&
       speaker.voice.embedding.size() != dimension) ||
      (!speaker.overlapped_voice.empty() && speaker.overlapped_voice.size() != dimension)) {
    throw std::invalid_argument("diarization window " + std::to_string(window_index) +
                                " has a voice of another dimension");
  }
  SpeakerObservation observation;
  observation.first_start_sec = speaker.segments.front().start_sec;
  observation.last_end_sec = speaker.segments.front().end_sec;
  for (const SherpaDiarizationSegment& segment : speaker.segments) {
    observation.first_start_sec = std::min(observation.first_start_sec, segment.start_sec);
    observation.last_end_sec = std::max(observation.last_end_sec, segment.end_sec);
  }
  observation.window_index = window_index;
  observation.observation_ordinal = ordinal;
  observation.voice = speaker.voice;
  observation.overlapped_voice = speaker.overlapped_voice;
  return observation;
}

void trace_observation(const SpeakerObservation& observation, std::int32_t id) {
  svp::core::trace_memory_event(
      "diarization.speaker_observation.new",
      {{"window_index", std::to_string(observation.window_index)},
       {"observation_ordinal", std::to_string(observation.observation_ordinal)},
       {"observation_id", std::to_string(id)},
       {"first_start_sec", std::to_string(observation.first_start_sec)},
       {"last_end_sec", std::to_string(observation.last_end_sec)},
       {"has_voice", observation.voice.status == DiarizationEmbeddingStatus::embedded
                         ? "true"
                         : "false"}});
}

}  // namespace

void fold_window(const DiarizationWindowMap& map, std::int32_t embedding_dim,
                 FoldedObservations& folded) {
  std::size_t ordinal = 0;
  for (const DiarizationWindowPiece& piece : map.pieces) {
    const auto first_id = static_cast<std::int32_t>(folded.observations.size());
    for (const DiarizationPieceSpeaker& speaker : piece.speakers) {
      const auto id = static_cast<std::int32_t>(folded.observations.size());
      folded.observations.push_back(
          observation_of(speaker, map.window_index, ordinal++, embedding_dim));
      trace_observation(folded.observations.back(), id);
      for (SherpaDiarizationSegment segment : speaker.segments) {
        segment.speaker_id = id;
        folded.segments.push_back(segment);
      }
    }
    for (std::size_t left = 0; left < piece.speakers.size(); ++left) {
      for (std::size_t right = left + 1; right < piece.speakers.size(); ++right) {
        if (speakers_overlap(piece.speakers[left].segments, piece.speakers[right].segments)) {
          folded.overlapping.emplace(first_id + static_cast<std::int32_t>(left),
                                     first_id + static_cast<std::int32_t>(right));
        }
      }
    }
    svp::core::check_memory_limit("diarization.window.piece",
                                  {{"window_index", std::to_string(map.window_index)},
                                   {"observations", std::to_string(folded.observations.size())}});
  }
}

}  // namespace svp::audio::sherpa_diarization_internal
