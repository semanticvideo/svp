#include "svp/audio/voice_selection/voice_observation_evidence.hpp"

namespace svp::audio::voice_selection {

VoiceObservationEvidenceDefect check_voice_observation_evidence(
    const VoiceObservationEvidence& evidence,
    const VoiceSampleTimeline& timeline,
    std::int64_t min_selected_speech_samples) {
  const auto& ranges = evidence.sampled_ranges;
  if (ranges.empty()) {
    // A below_minimum observation may have been fed nothing; it then has no
    // envelope to check.
    if (evidence.status == VoiceObservationStatus::embedded) {
      return VoiceObservationEvidenceDefect::no_sampled_ranges;
    }
    return evidence.sampled_sample_count == 0
               ? VoiceObservationEvidenceDefect::none
               : VoiceObservationEvidenceDefect::sample_count_mismatch;
  }
  for (const auto& range : ranges) {
    if (range.end <= range.start) {
      return VoiceObservationEvidenceDefect::empty_range;
    }
  }
  for (std::size_t index = 1; index < ranges.size(); ++index) {
    if (ranges[index].start <= ranges[index - 1].end) {
      return VoiceObservationEvidenceDefect::ranges_not_canonical;
    }
  }
  if (ranges.front().start < 0 || ranges.back().end > timeline.analyzed_sample_count) {
    return VoiceObservationEvidenceDefect::range_outside_analyzed_extent;
  }

  std::int64_t total = 0;
  for (const auto& range : ranges) {
    total += range.length();
  }
  if (total != evidence.sampled_sample_count) {
    return VoiceObservationEvidenceDefect::sample_count_mismatch;
  }
  if (evidence.status == VoiceObservationStatus::embedded &&
      total < min_selected_speech_samples) {
    return VoiceObservationEvidenceDefect::embedded_below_minimum;
  }
  if (evidence.status == VoiceObservationStatus::below_minimum &&
      total >= min_selected_speech_samples) {
    return VoiceObservationEvidenceDefect::below_minimum_reaches_minimum;
  }

  const auto envelope = media_envelope_of(ranges, timeline);
  if (!envelope.has_value() || envelope->start_us != evidence.start_us ||
      envelope->end_us != evidence.end_us) {
    return VoiceObservationEvidenceDefect::envelope_mismatch;
  }
  return VoiceObservationEvidenceDefect::none;
}

}  // namespace svp::audio::voice_selection
