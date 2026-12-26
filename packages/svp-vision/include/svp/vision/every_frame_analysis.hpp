#pragma once

// One dense scan of every frame of the primary video stream
// (dense_frame_scan.hpp), read by every analysis that needs each frame: picture
// health (RC2 §10.8), shot boundaries (RC2 §5.4), and camera shake and each
// shot's camera motion (RC2 §10.9, §12.2). The source is decoded once for all
// of them.

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/camera_shake/camera_shake_analysis.hpp"
#include "svp/vision/dense_scan/dense_frame_scan.hpp"
#include "svp/vision/picture_health/picture_health_analysis.hpp"
#include "svp/vision/shot_detection/shot_detection_result.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>

namespace svp::vision {

struct EveryFrameAnalysis {
  picture_health::PictureHealthResult picture_health;
  shot_detection::ShotDetectionResult shots;
  camera_shake::CameraShakeResult camera_shake;
};

// Frames scanned so far, and the frame count the source states (0 when it
// states none).
using ScanProgress = std::function<void(std::size_t scanned, std::size_t stated)>;

// Shots run from 0 to compute_media_duration_us(plan); there are none when
// that is unknown or no frame is timed before it. Throws std::runtime_error
// when the scan cannot run or decodes no frame.
[[nodiscard]] EveryFrameAnalysis analyze_every_frame(const media::MediaIngestPlan& plan,
                                                     const std::filesystem::path& ffmpeg_path,
                                                     const ScanProgress& progress = {});

}  // namespace svp::vision
