#pragma once

// Picture health spans (RC2 §10.8) found in the per-frame measurements of one
// dense scan, under picture_health_policy.hpp. A span is a run of decoded
// frames that all meet one measured condition; it records where it lies and
// what was measured inside it. It is an observation, not a verdict.

#include "svp/vision/dense_scan/frame_signals.hpp"
#include "svp/vision/picture_health/flash_transitions.hpp"
#include "svp/vision/picture_health/picture_health_record_names.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace svp::vision::picture_health {

// What the span detectors need of one frame's signals.
struct PictureFrameMeasure {
  double luma_mean = 0.0;
  double luma_min = 0.0;
  double luma_max = 0.0;
  std::uint32_t black_cells = 0;
  std::uint32_t crushed_cells = 0;
  std::uint32_t clipped_cells = 0;
  // Every cell of at least one visual field placement is crushed, or clipped.
  bool crushed_field = false;
  bool clipped_field = false;
  // Mean absolute difference from the held picture the frame repeats
  // (held_picture.hpp); empty when it repeats none.
  std::optional<double> held_delta;
};

// `signals` are the signals of `frame`, and `held_delta` its difference from
// the held picture.
[[nodiscard]] PictureFrameMeasure measure_picture(const dense_scan::DenseScanFrame& frame,
                                                  const dense_scan::FrameSignals& signals,
                                                  std::optional<double> held_delta);

// When each scanned frame is presented: [start, end) in microseconds from the
// primary presentation start. A frame without a source time has none and
// belongs to no span.
struct FrameInterval {
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
};

// Frames are placed by their times, not their decode order: a frame lasts
// until the next later time a timed frame starts, so frames that share a time
// share an interval and no two intervals partly overlap, even when the source
// repeats or reverses timestamps. The latest frames last the source's nominal
// frame duration, else the last gap between two times, else the shortest
// time a span may last.
[[nodiscard]] std::vector<std::optional<FrameInterval>> frame_intervals(
    const std::vector<std::optional<std::int64_t>>& frame_pts_us,
    std::optional<std::int64_t> nominal_frame_duration_us);

// The scanned range: from the earliest timed frame's start to the latest
// one's end; empty when no frame is timed.
[[nodiscard]] std::optional<FrameInterval> scan_range(
    const std::vector<std::optional<FrameInterval>>& intervals);

struct PictureSpan {
  SpanKind kind = SpanKind::black;
  std::int64_t start_us = 0;
  std::int64_t end_us = 0;
  // The decode index of the span's earliest frame.
  std::size_t first_frame = 0;
  std::size_t frame_count = 0;
  // The span starts where the scanned range starts, or ends where it ends
  // (scan_range).
  bool starts_at_head = false;
  bool ends_at_tail = false;
  // Mean luma of the span's frames, 0..1.
  double luma_mean = 0.0;
  // measurement_names(kind), with their values.
  nlohmann::json measurements = nlohmann::json::object();
};

// Every span of every kind, ordered by start, then kind, then end. A span is
// a run of frames in time order, so spans of one kind never overlap and every
// span lies inside the scanned range.
[[nodiscard]] std::vector<PictureSpan> find_picture_spans(
    const std::vector<PictureFrameMeasure>& frames,
    const std::vector<std::optional<FrameInterval>>& intervals,
    const std::vector<FlashTransition>& transitions);

}  // namespace svp::vision::picture_health
