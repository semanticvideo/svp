#pragma once

// The no-replay checks of a voice observation record under
// diarization_observation_samples_v1 (RC2 §16.2.8, voice observation rule 7).
// Diarization's choice of samples cannot be replayed without the audio, so
// the record is checked for internal consistency against the recorded
// timeline. The provenance count check spans records and stays with the
// caller.

#include "svp/audio/voice_selection/voice_sample_range.hpp"
#include "svp/audio/voice_selection/voice_selection_policy.hpp"

#include <cstdint>
#include <span>

namespace svp::audio::voice_selection {

enum class VoiceObservationStatus {
  embedded,
  below_minimum,
};

struct VoiceObservationEvidence {
  std::span<const SampleRange> sampled_ranges;
  std::int64_t sampled_sample_count = 0;
  VoiceObservationStatus status = VoiceObservationStatus::embedded;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

enum class VoiceObservationEvidenceDefect {
  none,
  // An embedded record has no sampled range, so it has no envelope. A
  // below_minimum record may have none: diarization fed it nothing, its
  // count is zero and it carries no start_us or end_us (the caller checks
  // their absence).
  no_sampled_ranges,
  // A range does not have start < end.
  empty_range,
  // Ranges are not in ascending start order, or two overlap or touch.
  ranges_not_canonical,
  // A range lies outside [0, analyzed_sample_count).
  range_outside_analyzed_extent,
  // sampled_sample_count differs from the summed range lengths.
  sample_count_mismatch,
  // An embedded record has fewer than min_selected_speech_samples.
  embedded_below_minimum,
  // A below_minimum record reaches min_selected_speech_samples.
  below_minimum_reaches_minimum,
  // start_us and end_us are not media_envelope_of the ranges.
  envelope_mismatch,
};

// Checks in the order of the enum and reports the first defect.
// min_selected_speech_samples is the speaker policy's minimum
// (kBoundedFinalSpeakerPcmV1 for policy version 1).
[[nodiscard]] VoiceObservationEvidenceDefect check_voice_observation_evidence(
    const VoiceObservationEvidence& evidence,
    const VoiceSampleTimeline& timeline,
    std::int64_t min_selected_speech_samples =
        kBoundedFinalSpeakerPcmV1.min_selected_speech_samples);

}  // namespace svp::audio::voice_selection
