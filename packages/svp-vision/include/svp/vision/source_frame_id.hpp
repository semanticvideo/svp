#pragma once

// Which source frame stands behind a decoded picture. A stage asks ffmpeg for
// a time, and ffmpeg answers with the frame its seek or its rate conversion
// selects, whose own time is usually another one (RC2 §12.1).

#include "svp/media/media_probe.hpp"
#include "svp/media/rational.hpp"

#include <nlohmann/json.hpp>

#include <compare>
#include <cstdint>
#include <optional>

namespace svp::vision {

// A frame of the source: the stream it was read from and its time there, both
// as the source states them.
struct SourceFrameId {
  std::int32_t stream_index = 0;
  std::int64_t pts = 0;
  media::Rational timebase;

  std::strong_ordering operator<=>(const SourceFrameId& other) const;
  bool operator==(const SourceFrameId& other) const;
};

struct SourceFrameTime {
  std::int64_t pts = 0;
  media::Rational timebase;
  // From the primary presentation start (RC2 §7 rules 8-11).
  std::int64_t pts_us = 0;
};

// When `frame` is presented in `stream`. Empty when it is a frame of another
// stream, or lies before the stream's stated start.
[[nodiscard]] std::optional<SourceFrameTime> source_frame_time(
    const SourceFrameId& frame, const media::VideoStreamProbe& stream);

// [stream index, pts, timebase numerator, timebase denominator], or null for
// an unknown frame, for results that cross between tasks.
[[nodiscard]] nlohmann::json source_frame_id_to_json(const std::optional<SourceFrameId>& frame);
// Strict inverse. Throws std::invalid_argument for anything else.
[[nodiscard]] std::optional<SourceFrameId> source_frame_id_from_json(const nlohmann::json& value);

}  // namespace svp::vision
