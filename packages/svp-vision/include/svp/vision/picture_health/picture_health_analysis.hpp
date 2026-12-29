#pragma once

// Picture health of the primary video stream (RC2 §10.8): the spans found in
// the per-frame signals of the dense scan (every_frame_analysis.hpp runs it).

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/dense_scan/dense_frame_scan.hpp"
#include "svp/vision/dense_scan/frame_signals.hpp"
#include "svp/vision/picture_health/flash_transitions.hpp"
#include "svp/vision/picture_health/held_picture.hpp"
#include "svp/vision/picture_health/picture_spans.hpp"

#include <cstddef>
#include <cstdint>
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

// Fed every scanned frame in order, then the scan's outcome.
class PictureHealthAnalyzer {
 public:
  explicit PictureHealthAnalyzer(const media::VideoStreamProbe& stream);

  void add(const dense_scan::DenseScanFrame& frame, const dense_scan::FrameSignals& signals);

  [[nodiscard]] PictureHealthResult finish(const dense_scan::DenseScanResult& scan);

 private:
  PictureHealthResult result_;
  HeldPictureTracker held_;
  FlashTransitionTracker flashes_;
  std::vector<PictureFrameMeasure> frames_;
};

}  // namespace svp::vision::picture_health
