#pragma once

// Speaker voice sample selection bounded_final_speaker_pcm_v1 (RC2 §16.2.8
// steps 2 and 3). Model-independent: the producer runs it to choose the
// samples it feeds the extractor, and the validator replays it from packaged
// evidence without audio.

#include "svp/audio/voice_selection/voice_sample_range.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace svp::audio::voice_selection {

struct SpeakerVoiceSelection {
  // Unique samples that survive the overlap subtraction and the span minimum.
  std::int64_t eligible_sample_count = 0;
  // Selected ranges in source order; touching ranges are merged, so the list
  // is canonical (ascending, neither overlapping nor touching).
  std::vector<SampleRange> selected_ranges;
  std::int64_t selected_sample_count = 0;
  // selected_sample_count reaches the policy's min_selected_speech_samples:
  // the speaker is embedded, otherwise insufficient_speech.
  bool meets_minimum = false;
};

// Selects one speaker's samples.
// - speaker_ranges: the speaker's evidence as sample ranges
//   (sample_range_inside of each evidence interval).
// - other_speaker_ranges: every other speaker's evidence on the same
//   waveform; overlap is derived from these intervals and subtracted.
// Ranges are clamped to [0, analyzed_sample_count) and empty ones dropped.
// Same-speaker ranges that overlap or touch are unioned before the
// subtraction. The rest is partitioned on the policy's window grid, and
// fragments shorter than min_span_samples are dropped.
//
// Selection then makes passes over the populated windows in start order. In
// each pass a window gives at most max_samples_per_window_visit (and no more
// than the remaining budget) from the start of its highest-ranked remaining
// span: descending sample count, then ascending start, then ascending end. A
// span's unselected suffix rejoins its window in that order. A take shorter
// than min_span_samples is skipped. Selection stops when max_file_samples is
// selected or a pass takes nothing. A suffix shorter than min_span_samples
// can never be taken: it ranks below every longer span of its window and its
// own take would be too short, so it is dropped as soon as it appears.
//
// The cost follows the number of ranges, never analyzed_sample_count or the
// length of a range, and every 64-bit input is safe: the validator calls this
// with whatever a package records. `policy` must satisfy
// check_voice_selection_policy.
[[nodiscard]] SpeakerVoiceSelection select_speaker_voice_samples(
    std::span<const SampleRange> speaker_ranges,
    std::span<const SampleRange> other_speaker_ranges,
    std::int64_t analyzed_sample_count,
    const SpeakerVoiceSelectionPolicy& policy = kBoundedFinalSpeakerPcmV1);

}  // namespace svp::audio::voice_selection
