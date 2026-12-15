#pragma once

// The IDs and source units of voice observation records (RC2 §16.2.8, voice
// observation rule 1), shared by the voice producer and the validator.

#include <cstdint>
#include <string>
#include <string_view>

namespace svp::audio::voice_selection {

// source_unit of a window-local observation on the windowed path, and of a
// chunk observation when the spectral fallback replaced those.
inline constexpr std::string_view kWindowObservationUnit = "diarization_window_observation";
inline constexpr std::string_view kFallbackChunkUnit = "fallback_chunk_observation";

// voiceobs_w<window index>_<observation ordinal>.
[[nodiscard]] std::string window_voice_observation_id(std::int64_t window_index,
                                                      std::int64_t observation_ordinal);
// voiceobs_c<chunk ordinal>.
[[nodiscard]] std::string chunk_voice_observation_id(std::int64_t chunk_ordinal);

}  // namespace svp::audio::voice_selection
