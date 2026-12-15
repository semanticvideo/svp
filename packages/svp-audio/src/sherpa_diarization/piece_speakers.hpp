#pragma once

// The speakers of one 5 s feed piece, taken from sherpa-onnx's segments
// without its speaker numbers: sherpa-onnx numbers each piece's speakers
// afresh, so a number says nothing outside its piece and two runs may number
// the same speakers differently.

#include "private.hpp"

#include <cstddef>
#include <vector>

namespace svp::audio::sherpa_diarization_internal {

using SpeakerSegments = std::vector<SherpaDiarizationSegment>;

// `segments` grouped by speaker. Each speaker's segments are in time order,
// and the speakers are ordered by those segments (earliest start, then
// earliest end, segment by segment), never by speaker_id. speaker_id is
// rewritten to the speaker's place in that order. Speakers with identical
// segments are interchangeable: nothing else is known about them.
[[nodiscard]] std::vector<SpeakerSegments> piece_speakers(const SpeakerSegments& segments);

// Whether the two speakers ever talk at the same time.
[[nodiscard]] bool speakers_overlap(const SpeakerSegments& left, const SpeakerSegments& right);

// What speaker `speaker` says while nobody else in the piece talks. Remnants
// shorter than kMinClippedSegmentDuration are dropped, as clipping drops
// them. Empty when somebody always talks over the speaker.
[[nodiscard]] SpeakerSegments clean_speech(const std::vector<SpeakerSegments>& speakers,
                                           std::size_t speaker);

}  // namespace svp::audio::sherpa_diarization_internal
