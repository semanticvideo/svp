#pragma once

#include "svp/models/reference_processor_model_ids.hpp"

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/face_capture/face_capture_options.hpp"
#include "svp/vision/frame_catalog.hpp"
#include "svp/vision/visual_entity_sampling.hpp"
#include "svp/vision/visual_tracking_quality.hpp"
#include "svp/vision/visual_entity_depth_schedule.hpp"
#include "svp/vision/visual_entity_cut_detection.hpp"
#include "svp/vision/visual_entity_detector.hpp"
#include "svp/vision/visual_entity_window_assembler.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace svp::vision {

using VisualEntityPipelineProgress =
    std::function<void(std::size_t current, std::size_t total)>;

struct VisualEntityPipelineOptions {
  VisualTrackingQuality quality = kDefaultVisualTrackingQuality;
  VisualEntityWindowAssemblerOptions assembly;
  VisualEntityDepthScheduleOptions depth_schedule;
  VisualEntityCutDetectionOptions cut_detection;
  VisualEntityDetectorOptions detector;
  std::string embedding_model_id = svp::models::kNomicEmbedVisionV15ModelId;
  std::string execution_provider = "cpu";
  // ThreadPlan depth and visual_entity_embedding roles; the detector's role
  // travels in `detector.threads`.
  svp::models::OrtThreadCounts depth_threads;
  svp::models::OrtThreadCounts embedding_threads;
  VisualEntityPipelineProgress on_progress;
  // Set when the build captures faces (RC2 §13.5). It works with tracking
  // off too: the windows then come from the default quality and look for
  // faces only.
  std::optional<face_capture::FaceCaptureOptions> faces;
};

// Whether a run with `options` has windows at all.
[[nodiscard]] inline bool visual_entity_windows_run(const VisualEntityPipelineOptions& options) {
  return visual_tracking_enabled(options.quality) || options.faces.has_value();
}

// The quality whose windows and cadence a run with `options` uses.
[[nodiscard]] inline VisualTrackingQuality visual_entity_window_quality(
    const VisualEntityPipelineOptions& options) {
  return visual_tracking_enabled(options.quality) ? options.quality
                                                  : kDefaultVisualTrackingQuality;
}

struct VisualEntityPipelineResult {
  AssembledVisualEntityResult assembled;
  std::size_t windows_planned = 0;
  std::size_t windows_processed = 0;
  std::size_t windows_succeeded = 0;
  std::size_t frames_attempted = 0;
  std::size_t frames_decoded = 0;
  std::size_t frames_missed = 0;
  std::vector<VisualEntityCutEvidence> cut_evidence;
  nlohmann::json failures = nlohmann::json::array();
  std::string blocker;
  // Set exactly when options.faces was.
  std::optional<face_capture::FaceCaptureResult> faces;
};

// Throws face_capture::FaceCaptureError when faces were asked for and cannot
// be captured.
[[nodiscard]] VisualEntityPipelineResult run_visual_entity_pipeline(
    const media::MediaIngestPlan& media_plan,
    const std::filesystem::path& ffmpeg_path,
    const std::filesystem::path& model_cache_root,
    const std::vector<std::pair<std::string, std::int64_t>>& shot_boundaries,
    FrameCatalog* frame_catalog = nullptr,
    const VisualEntityPipelineOptions& options = {});

}  // namespace svp::vision
