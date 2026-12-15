#include "svp/package/vision_lane_stages.hpp"

#include "svp/media/media_ingest_plan.hpp"
#include "svp/package/entity_writer.hpp"
#include "svp/package/face_artifact_writer.hpp"
#include "svp/package/visual_entity_artifact_writer.hpp"
#include "svp/vision/frame_catalog.hpp"
#include "svp/vision/visual_entity_pipeline.hpp"
#include "svp/vision/visual_entity_window_reduction.hpp"
#include "vision_lane_files.hpp"
#include "vision_lane_placeholders.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace svp::package {
namespace {

namespace faces = svp::vision::face_capture;

using RunTracking = std::function<svp::vision::VisualEntityPipelineResult(
    const svp::vision::VisualEntityPipelineOptions& options,
    const std::vector<std::pair<std::string, std::int64_t>>& shot_boundaries)>;

std::vector<std::pair<std::string, std::int64_t>> shot_boundaries(
    const std::vector<nlohmann::json>& shots) {
  std::vector<std::pair<std::string, std::int64_t>> boundaries;
  for (const auto& shot : shots) {
    if (shot.contains("id") && shot.contains("start_us")) {
      boundaries.emplace_back(shot["id"].get<std::string>(), shot["start_us"].get<std::int64_t>());
    }
  }
  return boundaries;
}

std::vector<faces::FaceShot> face_shots(const std::vector<nlohmann::json>& shots) {
  std::vector<faces::FaceShot> result;
  for (const auto& shot : shots) {
    result.push_back({.id = shot.at("id").get<std::string>(),
                      .start_us = shot.at("start_us").get<std::int64_t>(),
                      .end_us = shot.at("end_us").get<std::int64_t>()});
  }
  return result;
}

// The tracker's artifacts as the run streams them, then its records.
class TrackerArtifacts {
 public:
  TrackerArtifacts(const std::filesystem::path& staging_dir,
                   svp::vision::VisualEntityPipelineOptions& options)
      : staging_dir_(staging_dir), writer_(staging_dir) {
    options.assembly.artifact_sink =
        [this](const std::vector<svp::vision::TrackedRegion>& regions,
               const std::vector<svp::vision::MaskWriteEntry>& masks) {
          writer_.append(regions, masks);
        };
  }
  TrackerArtifacts(const TrackerArtifacts&) = delete;
  TrackerArtifacts& operator=(const TrackerArtifacts&) = delete;

  void finish(const svp::vision::EntityTrackResult& tracked, VisionTrackingStageResult& result) {
    std::set<std::string> retained_entity_ids;
    for (const auto& entity : tracked.entities) retained_entity_ids.insert(entity.entity_id);
    const auto streamed = writer_.finish(retained_entity_ids);
    const auto summary =
        write_visual_entity_artifacts(staging_dir_, tracked, nullptr, &streamed);
    result.masks_index_written = summary.masks_written;
    result.masks_blocks_written = summary.masks_written;
    result.processor = summary.processor_record;
  }

 private:
  const std::filesystem::path& staging_dir_;
  VisualEntityArtifactWriter writer_;
};

nlohmann::json write_captured_faces(const VisionLaneSettings& settings,
                                    const svp::vision::VisualEntityPipelineOptions& options,
                                    const faces::FaceCaptureResult& captured,
                                    const svp::vision::FrameCatalog* frame_catalog) {
  if (frame_catalog == nullptr) {
    throw std::logic_error("captured faces need the frame catalog that names their frames");
  }
  const svp::vision::VisualEntityPipelinePlan plan =
      svp::vision::plan_visual_entity_pipeline(*settings.media_plan, options);
  return write_face_artifacts(settings.staging_dir,
                              {.faces = captured,
                               .parameters = *plan.faces,
                               .raster = plan.face_raster,
                               .frames = *frame_catalog,
                               .model_cache_root = settings.model_cache_root,
                               .execution_provider = options.execution_provider});
}

// The stage around one tracking run: shots, options with the artifact sink
// and progress, the run itself, the entity/region/mask artifacts, the face
// artifacts, and the mask placeholder when nothing was written.
VisionTrackingStageResult tracking_stage(const VisionLaneSettings& settings,
                                         const svp::vision::FrameCatalog* frame_catalog,
                                         const SpatialProgressCallback& on_progress,
                                         const RunTracking& run) {
  VisionTrackingStageResult result;
  // Visual tracking owns its temporal coverage independently from the
  // five-frame foundation input shared by depth and embedding generation. It
  // processes bounded overlapping decode windows for dense temporal coverage
  // and cross-window identity handoff.
  if (vision_tracking_would_run(settings)) {
    svp::vision::VisualEntityPipelineOptions options = make_vision_tracking_options(settings);
    if (svp::vision::visual_entity_windows_run(options)) {
      const auto shots =
          detail::read_jsonl_records(settings.staging_dir / "timeline" / "shots.jsonl");
      if (options.faces) options.faces->shots = face_shots(shots);
      std::optional<TrackerArtifacts> tracker_artifacts;
      if (svp::vision::visual_tracking_enabled(options.quality)) {
        tracker_artifacts.emplace(settings.staging_dir, options);
      }
      if (on_progress) {
        options.on_progress = [&on_progress](std::size_t current, std::size_t total) {
          on_progress("visual_tracking", current, total, "");
        };
      }

      const auto run_result = run(options, shot_boundaries(shots));
      if (tracker_artifacts) {
        tracker_artifacts->finish(run_result.assembled.tracker_result, result);
      }
      if (run_result.faces) {
        result.face_processor =
            write_captured_faces(settings, options, *run_result.faces, frame_catalog);
      }
    }
  } else if (settings.face_capture) {
    throw faces::FaceCaptureError(
        "face capture needs the model runtime, a media plan and ffmpeg");
  }

  if (!settings.face_capture) write_face_capture_disabled(settings.staging_dir);
  if (!result.masks_index_written) {
    detail::write_mask_placeholder_files(settings.staging_dir);
    result.masks_index_written = true;
    result.masks_blocks_written = true;
  }
  return result;
}

}  // namespace

bool vision_tracking_would_run(const VisionLaneSettings& settings) {
  return settings.model_runtime_available && settings.media_plan != nullptr &&
         !settings.ffmpeg_path.empty();
}

svp::vision::VisualEntityPipelineOptions make_vision_tracking_options(
    const VisionLaneSettings& settings) {
  svp::vision::VisualEntityPipelineOptions entity_options;
  entity_options.execution_provider = "cpu";
  entity_options.detector.threads = settings.thread_plan.visual_entity_detection;
  entity_options.depth_threads = settings.thread_plan.depth;
  entity_options.embedding_threads = settings.thread_plan.visual_entity_embedding;
  const auto parsed_quality =
      svp::vision::parse_visual_tracking_quality(settings.visual_tracking_quality);
  if (!parsed_quality) {
    throw std::invalid_argument(
        "visual tracking quality must be off, low, medium, or high");
  }
  entity_options.quality = *parsed_quality;
  if (svp::vision::visual_tracking_enabled(entity_options.quality)) {
    entity_options.assembly.handoff_retention_us =
        svp::vision::visual_tracking_quality_policy(entity_options.quality)
            .window_overlap_us;
  }
  if (settings.face_capture) {
    // Both face models take their turn on the thread that decodes, before the
    // window's detector starts, so they share its threads.
    entity_options.faces.emplace();
    entity_options.faces->models = {
        .execution_provider = entity_options.execution_provider,
        .threads = settings.thread_plan.visual_entity_detection};
  }
  return entity_options;
}

VisionTrackingStageResult run_vision_tracking_stage(
    const VisionLaneSettings& settings,
    svp::vision::FrameCatalog* frame_catalog,
    const SpatialProgressCallback& on_progress) {
  return tracking_stage(
      settings, frame_catalog, on_progress,
      [&](const svp::vision::VisualEntityPipelineOptions& options,
          const std::vector<std::pair<std::string, std::int64_t>>& boundaries) {
        return svp::vision::run_visual_entity_pipeline(
            *settings.media_plan, settings.ffmpeg_path, settings.model_cache_root, boundaries,
            frame_catalog, options);
      });
}

VisionTrackingStageResult run_vision_tracking_reduce_stage(
    const VisionLaneSettings& settings,
    const svp::vision::VisualEntityPipelinePlan& plan,
    const VisualEntityWindowSource& source,
    const svp::vision::VisualEntityWindowRuntimeStatus& runtimes,
    svp::vision::FrameCatalog* frame_catalog,
    const SpatialProgressCallback& on_progress) {
  if (!vision_tracking_would_run(settings) || plan.windows.empty() || !source ||
      !svp::vision::visual_entity_windows_run(make_vision_tracking_options(settings))) {
    throw std::logic_error(
        "the tracking reduce step needs a tracking run's window plan and outcomes");
  }
  return tracking_stage(
      settings, frame_catalog, on_progress,
      [&](const svp::vision::VisualEntityPipelineOptions& options,
          const std::vector<std::pair<std::string, std::int64_t>>&) {
        return svp::vision::reduce_visual_entity_windows(
            options, plan, runtimes,
            {.catalog = frame_catalog, .registered_while_decoding = false}, source);
      });
}

}  // namespace svp::package
