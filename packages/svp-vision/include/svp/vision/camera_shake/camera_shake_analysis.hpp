#pragma once

// Camera shake of the primary video stream (RC2 §10.9) and each shot's
// dominant camera motion (RC2 §12.2), from the motion raster of the dense
// scan (every_frame_analysis.hpp runs it). The camera's motion is measured
// between every two consecutive frames as they are scanned; once the shots
// are known, each shot's frames are cut into stretches of one continuous
// view, whose paths give the spans and the shot's motion.

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/camera_shake/motion_batches.hpp"
#include "svp/vision/camera_shake/shake_spans.hpp"
#include "svp/vision/camera_shake/shot_camera_motion.hpp"
#include "svp/vision/dense_scan/dense_frame_scan.hpp"
#include "svp/vision/picture_health/picture_spans.hpp"
#include "svp/vision/shot_detection/detected_shots.hpp"
#include "svp/vision/shot_detection/transition.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace svp::vision::camera_shake {

struct CameraShakeResult {
  dense_scan::DenseScanStatus status = dense_scan::DenseScanStatus::complete;
  std::string scan_error;
  std::size_t frames_decoded = 0;
  std::size_t frames_timed = 0;
  // From the start of the first timed frame to the end of the last.
  std::optional<picture_health::FrameInterval> coverage;
  // The picture's display width over its height, which sets the visual
  // angle of a vertical shift.
  double display_aspect_ratio = 0.0;
  // Frames back to the frame the background was chosen against
  // (background_span_frames()); 0 when the stream states no frame rate.
  std::size_t background_span_frames = 0;
  // Frames inside a measured stretch, and the frame pairs of those stretches
  // whose motion was measured or taken from their neighbours.
  std::size_t frames_measured = 0;
  std::size_t pairs_measured = 0;
  std::size_t pairs_filled = 0;
  // Ordered by start; spans never overlap.
  std::vector<ShakeSpan> spans;
  // Each shot's dominant motion, in the order of the shots given to finish();
  // empty for a shot with no measured stretch.
  std::vector<std::optional<CameraMotion>> shot_motions;
};

// Fed every scanned frame in order, then the scan's outcome and the shots
// found in it.
class CameraShakeAnalyzer {
 public:
  explicit CameraShakeAnalyzer(const media::MediaIngestPlan& plan);

  void add(const dense_scan::DenseScanFrame& frame);

  // `transitions` are the shot boundaries the shots were made from, and
  // `dark_frames` marks each scanned frame that is black.
  [[nodiscard]] CameraShakeResult finish(const dense_scan::DenseScanResult& scan,
                                         const std::vector<shot_detection::DetectedShot>& shots,
                                         const std::vector<shot_detection::Transition>& transitions,
                                         const std::vector<bool>& dark_frames);

 private:
  double display_aspect_ratio_ = 0.0;
  std::size_t background_span_frames_ = 0;
  MotionBatches motions_;
};

}  // namespace svp::vision::camera_shake
