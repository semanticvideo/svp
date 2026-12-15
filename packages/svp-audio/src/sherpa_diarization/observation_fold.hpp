#pragma once

// Gathers the windows' maps into the recording's observations: one per
// speaker per feed piece.

#include "private.hpp"

#include <cstddef>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace svp::audio::sherpa_diarization_internal {

struct FoldedObservations {
  // In source order: by window, piece, then the piece's speaker order.
  std::vector<SpeakerObservation> observations;
  // Every segment; speaker_id is the index of its observation.
  std::vector<SherpaDiarizationSegment> segments;
  // The observations that talk at the same time, as ascending index pairs.
  std::set<std::pair<std::int32_t, std::int32_t>> overlapping;
};

// Appends window `map`, whose embeddings have `embedding_dim` values. Throws
// std::invalid_argument for a speaker without segments or with a voice of
// another dimension.
void fold_window(const DiarizationWindowMap& map, std::int32_t embedding_dim,
                 FoldedObservations& folded);

}  // namespace svp::audio::sherpa_diarization_internal
