#include "svp/vision/decoder_frame_time.hpp"

#include "svp/media/canonical_timing.hpp"

#include <limits>
#include <stdexcept>
#include <tuple>

namespace svp::vision {
namespace {

constexpr std::int64_t kMicrosecondsPerSecond = 1'000'000;
// Values of the JSON form.
constexpr std::size_t kJsonValues = 4;

auto ordered(const DecoderFrameTime& time) {
  return std::tie(time.pts, time.timebase.numerator, time.timebase.denominator, time.seek_us);
}

bool same_timebase(media::Rational left, media::Rational right) {
  return static_cast<__int128>(left.numerator) * right.denominator ==
         static_cast<__int128>(right.numerator) * left.denominator;
}

// The whole ticks ffmpeg takes `shift_us` for: it rounds its shift to the
// nearest tick, halves away from zero (av_rescale_q), once per command. Using
// its own rounding is what makes undoing the shift exact.
__int128 shift_ticks(__int128 shift_us, media::Rational timebase) {
  const __int128 numerator = shift_us * timebase.denominator;
  const __int128 denominator =
      static_cast<__int128>(timebase.numerator) * kMicrosecondsPerSecond;
  const __int128 half = denominator / 2;
  return numerator >= 0 ? (numerator + half) / denominator
                        : -((-numerator + half) / denominator);
}

}  // namespace

std::strong_ordering DecoderFrameTime::operator<=>(const DecoderFrameTime& other) const {
  return ordered(*this) <=> ordered(other);
}

bool DecoderFrameTime::operator==(const DecoderFrameTime& other) const {
  return ordered(*this) == ordered(other);
}

std::optional<SourceFrameTime> source_frame_time(const DecoderFrameTime& time,
                                                 const media::MediaProbe& probe,
                                                 const media::VideoStreamProbe& stream) {
  const media::Rational timebase = time.timebase;
  if (timebase.numerator <= 0 || timebase.denominator <= 0 ||
      !same_timebase(timebase, stream.timing.timebase)) {
    return std::nullopt;
  }
  // ffmpeg reads a container without a start time as starting at zero.
  const __int128 shift_us =
      static_cast<__int128>(time.seek_us) + probe.container_start_us.value_or(0);
  const __int128 pts = time.pts + shift_ticks(shift_us, timebase);
  if (pts < stream.timing.start_pts || pts > std::numeric_limits<std::int64_t>::max()) {
    return std::nullopt;
  }
  SourceFrameTime source{.pts = static_cast<std::int64_t>(pts), .timebase = timebase};
  source.pts_us = media::normalized_pts_to_microseconds(source.pts, timebase,
                                                        stream.timing.start_pts, timebase);
  return source;
}

nlohmann::json decoder_frame_time_to_json(const std::optional<DecoderFrameTime>& time) {
  if (!time) return nullptr;
  return nlohmann::json::array(
      {time->pts, time->timebase.numerator, time->timebase.denominator, time->seek_us});
}

std::optional<DecoderFrameTime> decoder_frame_time_from_json(const nlohmann::json& value) {
  if (value.is_null()) return std::nullopt;
  if (!value.is_array() || value.size() != kJsonValues) {
    throw std::invalid_argument("a decoder frame time must be null or four integers");
  }
  for (const nlohmann::json& part : value) {
    if (!part.is_number_integer()) {
      throw std::invalid_argument("a decoder frame time must be null or four integers");
    }
  }
  return DecoderFrameTime{.pts = value[0].get<std::int64_t>(),
                          .timebase = {.numerator = value[1].get<std::int64_t>(),
                                       .denominator = value[2].get<std::int64_t>()},
                          .seek_us = value[3].get<std::int64_t>()};
}

}  // namespace svp::vision
