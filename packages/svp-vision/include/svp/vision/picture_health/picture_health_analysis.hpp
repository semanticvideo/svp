#pragma once

// Picture health of the primary video stream (RC2 §10.8): one dense scan of
// every frame, its per-frame signals, and the spans found in them.

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/dense_scan/dense_frame_scan.hpp"
#include "svp/vision/picture_health/picture_spans.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace svp::vision::picture_health {

struct PictureHealthResult {
  dense_scan::DenseScanStatus status = dense_scan::DenseScanStatus::complete;
  // What stopped a partial scan.
  std::string scan_error;
  std::size_t frames_decoded = 0;
  std::size_t frames_timed = 0;
  // The frame count the source states, when it states one.
  std::optional<std::int64_t> frames_stated;
  // From the start of the first timed frame to the end of the last.
  std::optional<FrameInterval> coverage;
  // How many frames back a cell's change still counts toward a flash
  // transition (flash_transitions.hpp).
  std::size_t flash_coincidence_frames = 0;
  // Luma over every scanned frame, 0..1: the mean of frame means, the darkest
  // cell, and the brightest.
  double luma_mean = 0.0;
  double luma_min = 0.0;
  double luma_max = 0.0;
  // Frames at which some field placement made a flash transition.
  std::size_t flash_transitions = 0;
  std::vector<PictureSpan> spans;
};

// Frames scanned so far, and the frame count the source states (0 when it
// states none).
using ScanProgress = std::function<void(std::size_t scanned, std::size_t stated)>;

// Throws std::runtime_error when the scan cannot run or decodes no frame.
[[nodiscard]] PictureHealthResult analyze_picture_health(
    const media::MediaIngestPlan& plan, const std::filesystem::path& ffmpeg_path,
    const ScanProgress& progress = {});

}  // namespace svp::vision::picture_health
