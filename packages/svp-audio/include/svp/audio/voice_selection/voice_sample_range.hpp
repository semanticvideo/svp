#pragma once

// Integer half-open PCM sample ranges and their mapping to package media time
// (RC2 §16.2.8). Speaker voice selection and voice observation evidence both
// work on these ranges, so the builder that selects samples and the validator
// that replays the selection convert times the same way.

#include <cstdint>
#include <optional>
#include <span>

namespace svp::audio::voice_selection {

// [start, end) in samples of one analysis stream.
struct SampleRange {
  std::int64_t start = 0;
  std::int64_t end = 0;

  [[nodiscard]] constexpr std::int64_t length() const noexcept { return end - start; }

  bool operator==(const SampleRange&) const = default;
};

// The PCM and timeline mapping a voice processor records per source
// (RC2 §16.2.8, Provenance): its sample rate, the media time of sample zero,
// and how many samples were analyzed.
struct VoiceSampleTimeline {
  std::int64_t sample_rate_hz = 0;
  std::int64_t media_time_origin_us = 0;
  std::int64_t analyzed_sample_count = 0;
};

// The samples inside the media interval [start_us, end_us): the origin is
// subtracted, the start is rounded up and the end rounded down, so only whole
// samples inside the interval are kept, and the result is clamped to the
// analyzed extent [0, analyzed_sample_count) (RC2 §16.2.8 policy step 2).
// nullopt when nothing remains or the timeline has no positive sample rate.
[[nodiscard]] std::optional<SampleRange> sample_range_inside(
    std::int64_t start_us, std::int64_t end_us, const VoiceSampleTimeline& timeline);

// The media-time envelope that encloses `ranges` (RC2 §16.2.2: speaker voice
// rows carry the envelope of their selected samples). Rounds outward, start
// down and end up, so the half-open interval covers every sample even when a
// sample boundary falls between two microseconds. nullopt for an empty span,
// a timeline without a positive sample rate, or an envelope outside 64-bit
// media time.
struct MediaEnvelope {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;

  bool operator==(const MediaEnvelope&) const = default;
};

[[nodiscard]] std::optional<MediaEnvelope> media_envelope_of(
    std::span<const SampleRange> ranges, const VoiceSampleTimeline& timeline);

}  // namespace svp::audio::voice_selection
