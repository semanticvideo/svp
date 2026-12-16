#include "svp/vision/source_frame_id.hpp"

#include "svp/media/canonical_timing.hpp"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace svp::vision {
namespace {

// Values of the JSON form.
constexpr std::size_t kJsonValues = 4;

auto ordered(const SourceFrameId& frame) {
  return std::tie(frame.stream_index, frame.pts, frame.timebase.numerator,
                  frame.timebase.denominator);
}

bool same_timebase(media::Rational left, media::Rational right) {
  return static_cast<__int128>(left.numerator) * right.denominator ==
         static_cast<__int128>(right.numerator) * left.denominator;
}

}  // namespace

std::strong_ordering SourceFrameId::operator<=>(const SourceFrameId& other) const {
  return ordered(*this) <=> ordered(other);
}

bool SourceFrameId::operator==(const SourceFrameId& other) const {
  return ordered(*this) == ordered(other);
}

std::optional<SourceFrameTime> source_frame_time(const SourceFrameId& frame,
                                                 const media::VideoStreamProbe& stream) {
  const media::Rational timebase = frame.timebase;
  if (frame.stream_index != stream.index || timebase.numerator <= 0 ||
      timebase.denominator <= 0 || !same_timebase(timebase, stream.timing.timebase) ||
      frame.pts < stream.timing.start_pts) {
    return std::nullopt;
  }
  return SourceFrameTime{.pts = frame.pts,
                         .timebase = timebase,
                         .pts_us = media::normalized_pts_to_microseconds(
                             frame.pts, timebase, stream.timing.start_pts, timebase)};
}

nlohmann::json source_frame_id_to_json(const std::optional<SourceFrameId>& frame) {
  if (!frame) return nullptr;
  return nlohmann::json::array({frame->stream_index, frame->pts, frame->timebase.numerator,
                                frame->timebase.denominator});
}

std::optional<SourceFrameId> source_frame_id_from_json(const nlohmann::json& value) {
  if (value.is_null()) return std::nullopt;
  const auto refuse = [] {
    throw std::invalid_argument("a source frame must be null or four integers");
  };
  if (!value.is_array() || value.size() != kJsonValues) refuse();
  for (const nlohmann::json& part : value) {
    if (!part.is_number_integer()) refuse();
    if (part.is_number_unsigned() &&
        part.get<std::uint64_t>() > std::numeric_limits<std::int64_t>::max()) {
      refuse();
    }
  }
  const auto stream_index = value[0].get<std::int64_t>();
  if (stream_index < 0 || stream_index > std::numeric_limits<std::int32_t>::max()) refuse();
  return SourceFrameId{.stream_index = static_cast<std::int32_t>(stream_index),
                       .pts = value[1].get<std::int64_t>(),
                       .timebase = {.numerator = value[2].get<std::int64_t>(),
                                    .denominator = value[3].get<std::int64_t>()}};
}

}  // namespace svp::vision
