#include "svp/audio/voice_selection/voice_sample_range.hpp"

#include <algorithm>

namespace svp::audio::voice_selection {
namespace {

// Microseconds per second: package media time is integer microseconds.
constexpr __int128 kMicrosecondsPerSecond = 1'000'000;

__int128 floor_divide(__int128 numerator, __int128 denominator) {
  const __int128 quotient = numerator / denominator;
  return (numerator % denominator != 0 && (numerator < 0) != (denominator < 0))
             ? quotient - 1
             : quotient;
}

__int128 ceil_divide(__int128 numerator, __int128 denominator) {
  return -floor_divide(-numerator, denominator);
}

}  // namespace

std::optional<SampleRange> sample_range_inside(std::int64_t start_us,
                                               std::int64_t end_us,
                                               const VoiceSampleTimeline& timeline) {
  if (timeline.sample_rate_hz <= 0) {
    return std::nullopt;
  }
  const __int128 rate = timeline.sample_rate_hz;
  const __int128 start_relative =
      static_cast<__int128>(start_us) - timeline.media_time_origin_us;
  const __int128 end_relative = static_cast<__int128>(end_us) - timeline.media_time_origin_us;
  __int128 start = ceil_divide(start_relative * rate, kMicrosecondsPerSecond);
  __int128 end = floor_divide(end_relative * rate, kMicrosecondsPerSecond);
  start = std::max<__int128>(start, 0);
  end = std::min<__int128>(end, timeline.analyzed_sample_count);
  if (end <= start) {
    return std::nullopt;
  }
  return SampleRange{.start = static_cast<std::int64_t>(start),
                     .end = static_cast<std::int64_t>(end)};
}

std::optional<MediaEnvelope> media_envelope_of(std::span<const SampleRange> ranges,
                                               const VoiceSampleTimeline& timeline) {
  if (ranges.empty() || timeline.sample_rate_hz <= 0) {
    return std::nullopt;
  }
  std::int64_t first = ranges.front().start;
  std::int64_t last = ranges.front().end;
  for (const auto& range : ranges) {
    first = std::min(first, range.start);
    last = std::max(last, range.end);
  }
  const __int128 rate = timeline.sample_rate_hz;
  const __int128 start =
      timeline.media_time_origin_us + floor_divide(first * kMicrosecondsPerSecond, rate);
  const __int128 end =
      timeline.media_time_origin_us + ceil_divide(last * kMicrosecondsPerSecond, rate);
  return MediaEnvelope{.start_us = static_cast<std::int64_t>(start),
                       .end_us = static_cast<std::int64_t>(end)};
}

}  // namespace svp::audio::voice_selection
