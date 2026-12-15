#pragma once

// The voice of one diarization observation: what its observation record
// carries and what diarization groups speakers by.

#include "private.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace svp::audio::sherpa_diarization_internal {

// Measures the voice in `speech` (segments in time order) from
// `all_samples`, whose first sample is `sample_base`, in one extractor run.
// A voice observation record names exact, non-overlapping samples (RC2
// Section 16.2.8, voice observation rule 3), so no sample is taken twice.
// `speech` without enough samples gives below_minimum and no extractor run.
[[nodiscard]] DiarizationObservationVoice embed_observation(
    const SherpaDiarizationApi& api,
    const void* extractor,
    int32_t embedding_dim,
    const std::vector<float>& all_samples,
    std::size_t sample_base,
    const std::vector<SherpaDiarizationSegment>& speech);

}  // namespace svp::audio::sherpa_diarization_internal
