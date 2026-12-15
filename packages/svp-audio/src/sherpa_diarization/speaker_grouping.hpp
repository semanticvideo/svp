#pragma once

// Who is who across a recording: groups the speakers of every 5 s feed piece
// into the final speakers by voice alone.
//
// The margins below were measured on 19 recordings with known speakers (1 to
// 4 people; interviews, walk-and-talks, a phone call, several single
// presenters), with sherpa-onnx's pyannote segmentation 3.0 and 3D-Speaker
// eres2net base. Another voice model needs them measured again.

#include "private.hpp"

#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace svp::audio::sherpa_diarization_internal {

// Two voices join when their match is at least this share of how well each
// already matches itself. How alike one person's measurements are varies far
// more between recordings (room, microphone, distance) than this share does.
// Joins of one person's speech reached 0.61 or more, joins of two people 0.52
// or less; every share from 0.525 to 0.60 gives the right speakers on all 19
// recordings, 0.50 joins two people on one and 0.625 splits people on two.
inline constexpr double kMinRelativeVoiceMatch = 0.55;

// No match below this joins, whatever the voices' own matches. It is the only
// limit between two single measurements, which have no own match yet. 0.20 to
// 0.30 change no speaker count; 0.35 splits one person.
inline constexpr double kMinVoiceMatch = 0.25;

// Clean speech a measurement needs to start or shape a speaker, in samples.
// With 2.4 to 4 s of speech a single threshold tells same from different
// speakers 97% of the time, with 0.9 to 1.5 s only 86 to 88%.
inline constexpr std::int64_t kMinVoiceToStartSpeakerSamples =
    static_cast<std::int64_t>(kDiarizationSampleRate) * 3 / 2;

// Clean speech a group needs in total to be a speaker, in samples. Groups
// that were not a person held at most 2.1 s; the least talkative real speaker
// held 3.9 s.
inline constexpr std::int64_t kMinSpeakerSpeechSamples =
    static_cast<std::int64_t>(kDiarizationSampleRate) * 3;

// The final speaker of each observation, numbered from 0 in the order the
// speakers first talk. `overlapping` holds the observations (as ascending
// index pairs) that talk at the same time. A pure function of its arguments:
//
// 1. Observations with kMinVoiceToStartSpeakerSamples of clean speech are
//    joined by voice (join_voices); two that overlap never share a speaker.
//    When no observation has that much, every one with a voice takes part.
// 2. Groups with kMinSpeakerSpeechSamples of clean speech are the speakers.
//    When none has that much, the one with the most speech is the only one.
// 3. Every other observation goes to the closest speaker by voice, its own or
//    else what is heard of it under somebody else. With neither it goes to
//    the closest in time; a speaker it talks over counts only when it talks
//    over all of them.
//
// Without a single voice heard alone there is nothing to tell speakers apart
// by, and every observation is speaker 0.
[[nodiscard]] std::vector<std::int32_t> group_speaker_observations(
    const std::vector<SpeakerObservation>& observations,
    const std::set<std::pair<std::int32_t, std::int32_t>>& overlapping);

}  // namespace svp::audio::sherpa_diarization_internal
