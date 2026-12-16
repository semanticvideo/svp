#pragma once

// When the source frame behind a decoded picture is presented. A stage asks
// ffmpeg for a time, and ffmpeg answers with the frame its seek or its rate
// conversion selects, whose own time is usually another one (RC2 §12.1).

#include "svp/media/media_probe.hpp"
#include "svp/media/rational.hpp"

#include <nlohmann/json.hpp>

#include <compare>
#include <cstdint>
#include <optional>

namespace svp::vision {

// A source frame's time as ffmpeg's decoder gave it. Its clock starts at the
// time the command sought to, so `pts` is not yet the source's own.
struct DecoderFrameTime {
  std::int64_t pts = 0;
  // The video stream's timebase.
  media::Rational timebase;
  // The command's seek, relative to the container's start.
  std::int64_t seek_us = 0;

  std::strong_ordering operator<=>(const DecoderFrameTime& other) const;
  bool operator==(const DecoderFrameTime& other) const;
};

// The same frame's time as the source states it.
struct SourceFrameTime {
  std::int64_t pts = 0;
  media::Rational timebase;
  // From the primary presentation start (RC2 §7 rules 8-11).
  std::int64_t pts_us = 0;
};

// Undoes the decoder's shift of `time`. Empty when the decoder read a stream
// with another timebase than `stream`, or the frame lies before the stream's
// stated start, so its time cannot be stated.
[[nodiscard]] std::optional<SourceFrameTime> source_frame_time(
    const DecoderFrameTime& time, const media::MediaProbe& probe,
    const media::VideoStreamProbe& stream);

// [pts, timebase numerator, timebase denominator, seek_us], or null without
// a time, for results that cross between tasks.
[[nodiscard]] nlohmann::json decoder_frame_time_to_json(
    const std::optional<DecoderFrameTime>& time);
// Strict inverse. Throws std::invalid_argument for anything else.
[[nodiscard]] std::optional<DecoderFrameTime> decoder_frame_time_from_json(
    const nlohmann::json& value);

}  // namespace svp::vision
