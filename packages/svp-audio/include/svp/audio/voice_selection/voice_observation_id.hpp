#pragma once

// The IDs and source unit of voice observation records (RC2 §16.2.8, voice
// observation rule 1), shared by the voice producer and the validator.

#include <cstdint>
#include <string>
#include <string_view>

namespace svp::audio::voice_selection {

// source_unit of every record: one speaker of one diarization feed piece.
inline constexpr std::string_view kWindowObservationUnit = "diarization_window_observation";

// voiceobs_w<window index>_<observation ordinal>.
[[nodiscard]] std::string window_voice_observation_id(std::int64_t window_index,
                                                      std::int64_t observation_ordinal);

}  // namespace svp::audio::voice_selection
