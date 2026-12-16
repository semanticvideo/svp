#pragma once

#include "svp/media/media_probe.hpp"

#include <nlohmann/json_fwd.hpp>
#include <vector>

namespace svp::audio {

// What audio_absence.json names the list. It is written only when there are
// such streams.
inline constexpr const char* kUndecodableAudioStreamsField = "undecodable_audio_streams";

// One undecodable-audio-stream.schema.json entry for each stream. What the
// probe did not report is left out.
[[nodiscard]] nlohmann::json undecodable_audio_streams_to_json(
    const std::vector<svp::media::AudioStreamProbe>& streams);

}  // namespace svp::audio
