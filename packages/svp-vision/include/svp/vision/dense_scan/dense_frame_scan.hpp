#pragma once

// The dense scan: one FFmpeg decode of every frame of the primary video
// stream, each scaled to the scan raster (dense_scan_policy.hpp) and handed to
// a visitor as it arrives. Anything that needs a per-frame signal over the
// whole stream reads it from one scan instead of decoding the source again:
// picture health, shot boundaries and camera motion.
//
// Coverage contract: every frame the decoder outputs is visited once, in
// presentation order, at the source frame rate (no frame is dropped or
// repeated to reach a constant rate). A frame the decoder cannot output, such
// as one behind a corrupt packet, is not visited and leaves a gap between the
// times of its neighbours. Every visited frame carries its source
// presentation time, taken from the source's own timestamps with exact
// rational arithmetic (RC2 §7); a frame without a usable timestamp is visited
// with none.

#include "svp/media/media_ingest_plan.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace svp::vision::dense_scan {

struct DenseScanFrame {
  // Position in decode output order, from 0.
  std::size_t index = 0;
  std::span<const std::uint8_t> rgb;
  // The same frame on the motion raster.
  std::span<const std::uint8_t> motion;
};

// Called once per decoded frame, in order. `frame.rgb` holds kFrameBytes of
// kPixelFormat and `frame.motion` kMotionFrameBytes of kMotionPixelFormat, in
// row order; both are valid only during the call.
using DenseFrameVisitor = std::function<void(const DenseScanFrame& frame)>;

enum class DenseScanStatus {
  // The decoder read the stream to its end.
  complete,
  // The decoder stopped with an error after at least one frame; the frames
  // before the error were visited.
  partial,
};

struct DenseScanResult {
  DenseScanStatus status = DenseScanStatus::complete;
  std::size_t frames_decoded = 0;
  // Presentation time of each visited frame, in microseconds from the primary
  // presentation start, by frame index. Empty for a frame without one.
  std::vector<std::optional<std::int64_t>> frame_pts_us;
  // The source's own nominal frame duration (from its average frame rate), in
  // microseconds; empty when the source states no usable rate.
  std::optional<std::int64_t> nominal_frame_duration_us;
  // When status is partial: what the decoder reported.
  std::string error;
};

// The stream's nominal frame duration in microseconds, from its average frame
// rate; empty when it states no usable rate.
[[nodiscard]] std::optional<std::int64_t> nominal_frame_duration_us(
    const media::VideoStreamProbe& stream);

// Scans every frame of plan.primary_video_stream. Throws std::runtime_error
// when FFmpeg cannot start or no frame at all can be decoded.
[[nodiscard]] DenseScanResult scan_every_frame(const media::MediaIngestPlan& plan,
                                               const std::filesystem::path& ffmpeg_path,
                                               const DenseFrameVisitor& visit);

}  // namespace svp::vision::dense_scan
