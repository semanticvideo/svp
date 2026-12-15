#pragma once

// The embeddings of one diarization observation: the one diarization decides
// on, and the voice evidence its observation record carries.

#include "private.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace svp::audio::sherpa_diarization_internal {

struct ObservationEmbedding {
  // compute_bounded_speaker_embedding of the observation's segments.
  std::vector<float> diarization;
  DiarizationObservationVoice voice;
};

// Embeds `speaker_segments` from `all_samples`, whose first sample is
// `sample_base`. A voice observation record names exact, non-overlapping
// samples (RC2 Section 16.2.8, voice observation rule 3), so its embedding
// never takes a sample twice. Only an observation whose segments overlap has
// two different inputs and runs the extractor twice.
[[nodiscard]] ObservationEmbedding embed_observation(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<SherpaDiarizationSegment>& speaker_segments);

}  // namespace svp::audio::sherpa_diarization_internal
