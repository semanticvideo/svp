#pragma once

// The speech each speaker of one waveform does not share with another speaker
// (RC2 §16.2.8 policy steps 1 and 2), for every speaker in one pass.

#include "svp/audio/voice_selection/voice_sample_range.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace svp::validation::speaker_voice {

// One evidence interval of the waveform's speaker number `speaker`, in media
// time.
struct SpeakerInterval {
  std::size_t speaker = 0;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

// How much the replay did. It grows with the number of intervals, never with
// the number of speaker pairs.
struct ExclusiveSpeechWork {
  std::size_t converted_intervals = 0;
  std::size_t swept_boundaries = 0;
};

struct ExclusiveSpeech {
  // By speaker number: ascending ranges that neither overlap nor touch,
  // exactly the speaker's unioned evidence minus everyone else's.
  std::vector<std::vector<svp::audio::voice_selection::SampleRange>> ranges;
  ExclusiveSpeechWork work;
};

// Converts each interval once (sample_range_inside) and sweeps the boundaries
// once, keeping the samples at which exactly one speaker is active. Every
// `speaker` is below `speaker_count`.
[[nodiscard]] ExclusiveSpeech exclusive_speech(
    const std::vector<SpeakerInterval>& intervals, std::size_t speaker_count,
    const svp::audio::voice_selection::VoiceSampleTimeline& timeline);

}  // namespace svp::validation::speaker_voice
