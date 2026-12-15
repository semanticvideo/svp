#pragma once

// The vision lane of a package build, one function per stage, so each stage
// can run as its own task (RC2 §5.16, §20.1-§20.2) and a resumed build can
// skip the stages it already finished.
//
// Composing the stages in this order reproduces
// write_spatial_and_embedding_placeholders exactly (that function is built
// from them):
//
//   decode_vision_lane_canonical_frames
//     ├─ run_vision_depth_stage            (spatial/depth.*)
//     └─ run_vision_ocr_stage              (text/)
//          └─ run_vision_text_embedding_stage   (produced vectors, no files)
//   run_vision_tracking_stage               (spatial/masks.*, spatial/regions.*,
//                                            entities/, provenance/face_capture.json;
//                                            vision_tracking_stage.cpp)
//   combine_vision_lane_results             (summary + processor records)
//
// No stage writes provenance/processors.jsonl: each returns its processor
// records and combine_vision_lane_results collects them for the caller.
//
// The text embedding stage is a producer only: it returns the sets and vectors
// it inferred and writes nothing. The package embedding join, downstream of
// both lanes, checks them against the required sources and commits
// embeddings/ through commit_package_embeddings.
//
// Each stage result round-trips through JSON (to_json / *_from_json) so it can
// cross a task boundary unchanged.

#include "svp/models/thread_plan.hpp"
#include "svp/package/embedding_block_writer.hpp"
#include "svp/package/spatial_embedding_placeholders.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/depth_frame_work.hpp"
#include "svp/vision/embedding_generation.hpp"
#include "svp/vision/evidence_crop_work.hpp"
#include "svp/vision/entity_crop_embedding_work.hpp"
#include "svp/vision/inference_performance.hpp"
#include "svp/vision/keyframe_embedding_work.hpp"
#include "svp/vision/ocr_frame_detections.hpp"
#include "svp/vision/ocr_generation.hpp"
#include "svp/vision/ocr_sample_plan.hpp"
#include "svp/vision/pp_ocr.hpp"
#include "svp/vision/text_embedding_work.hpp"
#include "svp/vision/visual_entity_pipeline.hpp"
#include "svp/vision/visual_entity_window.hpp"

#include <filesystem>
#include <functional>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace svp::media { struct MediaIngestPlan; }
namespace svp::vision { class FrameCatalog; }

namespace svp::package {

// Where a build sends the per-item work of its vision stages
// (svp/vision/dispatched_work.hpp). Every hook is empty unless the build is
// --distributed; an empty hook means the stage does the work itself.
struct VisionWorkDispatch {
  svp::vision::EvidenceCropDispatcher evidence_crops;
  svp::vision::TextEmbeddingDispatcher text_embeddings;
  svp::vision::KeyframeEmbeddingDispatcher keyframe_embeddings;
  // The embedding join's entity primary crops.
  svp::vision::EntityCropEmbeddingDispatcher entity_crop_embeddings;
  svp::vision::DepthFrameDispatcher depth_frames;
};

// Embedding inference over staging: svp::vision::generate_embeddings unless a
// build substitutes another (BuildPipelineOptions::embedding_generator).
using VisionEmbeddingGenerator = std::function<svp::vision::EmbeddingGenerationResult(
    const svp::vision::EmbeddingGenerationOptions&, const std::filesystem::path& staging_dir)>;

// Inputs every vision stage shares. `media_plan` may be null (the legacy
// placeholder-only path used by package tests).
struct VisionLaneSettings {
  std::filesystem::path staging_dir;
  bool model_runtime_available = false;
  nlohmann::json media_plan_json;
  std::filesystem::path model_cache_root;
  const svp::media::MediaIngestPlan* media_plan = nullptr;
  std::filesystem::path ffmpeg_path;
  svp::vision::InferencePerformanceOptions performance;
  svp::models::ThreadPlan thread_plan;
  std::string visual_tracking_quality{
      svp::vision::kDefaultVisualTrackingQualityName};
  // Captures the face appearance layer (RC2 §13.5). Works at every tracking
  // quality, `off` included.
  bool face_capture = false;
  VisionWorkDispatch dispatch;
  // Empty: svp::vision::generate_embeddings, which needs the model runtime.
  // A substitute replaces inference only and runs without the runtime.
  VisionEmbeddingGenerator embedding_generator;
};

// Depth over the canonical frames, or the honest depth placeholder.
struct VisionDepthStageResult {
  bool depth_index_written = false;
  bool depth_blocks_written = false;
  bool depth_placeholder_written = false;
  bool depth_generation_run = false;
  bool depth_model_available = false;
  bool depth_model_verified = false;
  bool depth_frame_input_available = false;
  // Null when depth was not attempted (no model runtime).
  nlohmann::json depth_generation_detail;
  // The depth processor record, or the spatial placeholder record.
  nlohmann::json processor;
};

// OCR, numeric values, and evidence crops.
struct VisionOcrStageResult {
  bool ocr_available = false;
  bool ocr_frame_input_available = false;
  bool ocr_detection_run = false;
  bool ocr_recognition_run = false;
  std::size_t text_observation_count = 0;
  std::size_t numeric_value_count = 0;
  nlohmann::json ocr_generation_detail;
  std::vector<nlohmann::json> processors;
};

// Text observation and shot keyframe embeddings as produced, before any
// commit.
struct VisionTextEmbeddingStageResult {
  bool embedding_generation_run = false;
  bool embedding_model_available = false;
  // Null when embeddings were not attempted (no model runtime).
  nlohmann::json embedding_generation_detail;
  // The embedding processor record, or the not-run record when there was no
  // model runtime.
  nlohmann::json processor;
  // The produced sets and vectors and why any are missing (`blocker`). Not
  // part of to_json: the builder carries them to the package embedding join
  // in their own task state.
  svp::vision::EmbeddingGenerationResult produced;
};

// Visual entity tracking, masks, and regions, or the empty mask placeholder,
// and the face appearance layer when it was asked for.
struct VisionTrackingStageResult {
  bool masks_index_written = false;
  bool masks_blocks_written = false;
  // The visual entity tracker's processor record; null when tracking did not
  // run.
  nlohmann::json processor;
  // The face capture processor record; null when face capture was off.
  nlohmann::json face_processor;
};

// Decodes the canonical frames shared by depth and OCR. Empty (not attempted)
// without a media plan or ffmpeg path.
[[nodiscard]] svp::vision::DecodedCanonicalFrames
decode_vision_lane_canonical_frames(const VisionLaneSettings& settings,
                                    svp::vision::FrameCatalog* frame_catalog);

[[nodiscard]] VisionDepthStageResult run_vision_depth_stage(
    const VisionLaneSettings& settings,
    const svp::vision::DecodedCanonicalFrames& frames,
    const SpatialProgressCallback& on_progress);

[[nodiscard]] VisionOcrStageResult run_vision_ocr_stage(
    const VisionLaneSettings& settings,
    const svp::vision::DecodedCanonicalFrames& frames,
    svp::vision::FrameCatalog* frame_catalog,
    const SpatialProgressCallback& on_progress);

// The OCR stage's options for these settings, exactly as run_vision_ocr_stage
// uses them. A build that runs OCR as frame-batch tasks plans the sample
// schedule (svp::vision::plan_ocr_samples) and PP-OCR options
// (svp::vision::make_ocr_pp_ocr_options) from these, so its batches decode
// and recognize exactly what the stage would. `on_progress` is captured by
// reference and must outlive the options' use.
[[nodiscard]] svp::vision::OcrGenerationOptions make_vision_ocr_options(
    const VisionLaneSettings& settings,
    svp::vision::FrameCatalog* frame_catalog,
    const SpatialProgressCallback& on_progress);

// The OCR stage's reduce step for frame-batch results (plan §2.4 item 3): the
// result run_vision_ocr_stage would return when the stage ran the same sample
// plan in this process. `pp_ocr_session` (from `pp_ocr_options`) serves the
// evidence-crop re-read. Throws svp::vision::OcrFrameBatchReductionError when
// the batches do not cover the plan; other stage errors become the stage's
// blocker, as they do in run_vision_ocr_stage.
[[nodiscard]] VisionOcrStageResult run_vision_ocr_reduce_stage(
    const VisionLaneSettings& settings,
    const svp::vision::OcrSamplePlan& plan,
    std::vector<std::vector<svp::vision::OcrSampleDetections>> batch_results,
    const svp::vision::PpOcrSession& pp_ocr_session,
    const svp::vision::PpOcrOptions& pp_ocr_options,
    svp::vision::FrameCatalog* frame_catalog,
    const SpatialProgressCallback& on_progress);

// Reads text/text_observations.jsonl written by the OCR stage and
// timeline/shots.jsonl, and infers their vectors without writing anything.
// Without a model runtime it infers nothing. A missing vector is never
// decided here: the package embedding join fails the build when a required
// source has none.
[[nodiscard]] VisionTextEmbeddingStageResult run_vision_text_embedding_stage(
    const VisionLaneSettings& settings,
    const SpatialProgressCallback& on_progress);

// Commits produced sets and vectors into staging_dir/embeddings/ through the
// package's embedding block writer; an empty `produced` commits empty
// embedding files. Throws EmbeddingWriteError when a set, row or vector is
// rejected or a file cannot be written. The package embedding join is the
// only caller in a build.
EmbeddingCommitSummary commit_package_embeddings(
    const std::filesystem::path& staging_dir,
    const svp::vision::EmbeddingGenerationResult& produced);

// Reads timeline/shots.jsonl. Throws std::invalid_argument for an unknown
// tracking quality when tracking would run, and
// svp::vision::face_capture::FaceCaptureError when faces were asked for and
// cannot be captured.
[[nodiscard]] VisionTrackingStageResult run_vision_tracking_stage(
    const VisionLaneSettings& settings,
    svp::vision::FrameCatalog* frame_catalog,
    const SpatialProgressCallback& on_progress);

// True when run_vision_tracking_stage reads its options and may run the
// tracker: a model runtime, a media plan, and an ffmpeg path. (The quality
// may still be `off`.)
[[nodiscard]] bool vision_tracking_would_run(const VisionLaneSettings& settings);

// The tracking stage's options for these settings, exactly as
// run_vision_tracking_stage uses them, before it adds the shots, artifact sink
// and progress of one run. Throws std::invalid_argument for an unknown quality.
// A build that runs tracking windows as tasks plans the windows
// (svp::vision::plan_visual_entity_pipeline) and their task parameters from
// these, so each window runs exactly what the stage would.
[[nodiscard]] svp::vision::VisualEntityPipelineOptions make_vision_tracking_options(
    const VisionLaneSettings& settings);

// Window `index`'s outcome, decoded when the fold asks for it.
using VisualEntityWindowSource =
    std::function<svp::vision::VisualEntityWindowOutcome(std::size_t index)>;

// The tracking stage's reduce step (plan §2.4 item 9): folds window outcomes
// computed elsewhere, one per window of `plan` in window order, with the
// runtimes they ran with, and writes what run_vision_tracking_stage writes
// when it ran the same windows in this process. `source` is asked for each
// window once, in window order, only after the window before it has been
// folded, so like the stage this holds one decoded window at a time.
// `frame_catalog` receives the windows' decoded frames. Throws
// std::logic_error unless this run has windows
// (svp::vision::visual_entity_windows_run), and FaceCaptureError as the stage
// does.
[[nodiscard]] VisionTrackingStageResult run_vision_tracking_reduce_stage(
    const VisionLaneSettings& settings,
    const svp::vision::VisualEntityPipelinePlan& plan,
    const VisualEntityWindowSource& source,
    const svp::vision::VisualEntityWindowRuntimeStatus& runtimes,
    svp::vision::FrameCatalog* frame_catalog,
    const SpatialProgressCallback& on_progress);

// The lane summary and the processor records the package's final stage
// merges, in the lane's order (OCR, then depth, then embeddings, then the
// tracker when tracking ran, then face capture when it did).
struct VisionLaneOutcome {
  SpatialEmbeddingPlaceholderSummary summary;
  std::vector<nlohmann::json> processor_records;
};

[[nodiscard]] VisionLaneOutcome combine_vision_lane_results(
    bool model_runtime_available,
    const VisionDepthStageResult& depth,
    const VisionOcrStageResult& ocr,
    const VisionTextEmbeddingStageResult& embeddings,
    const VisionTrackingStageResult& tracking);

[[nodiscard]] nlohmann::json to_json(const VisionDepthStageResult& result);
[[nodiscard]] nlohmann::json to_json(const VisionOcrStageResult& result);
[[nodiscard]] nlohmann::json to_json(const VisionTextEmbeddingStageResult& result);
[[nodiscard]] nlohmann::json to_json(const VisionTrackingStageResult& result);

// Inverses of to_json; throw nlohmann::json::exception for a malformed value.
[[nodiscard]] VisionDepthStageResult vision_depth_stage_result_from_json(
    const nlohmann::json& value);
[[nodiscard]] VisionOcrStageResult vision_ocr_stage_result_from_json(
    const nlohmann::json& value);
[[nodiscard]] VisionTextEmbeddingStageResult
vision_text_embedding_stage_result_from_json(const nlohmann::json& value);
[[nodiscard]] VisionTrackingStageResult vision_tracking_stage_result_from_json(
    const nlohmann::json& value);

}  // namespace svp::package
