#pragma once

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/build_progress.hpp"
#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/frame_catalog.hpp"
#include "svp/vision/real_frame_color_sampling.hpp"
#include "svp/vision/shot_detection/shot_detection_result.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace svp::builder {

struct BuildPipelineContext {
  const BuildPipelineOptions& options;
  const BuildStageExecutionPlan& stage_plan;
  const svp::media::MediaIngestPlan& plan;
  const std::filesystem::path& staging_dir;
  const svp::models::ThreadPlan& thread_plan;
  bool model_runtime_available = false;
  nlohmann::json& output;
  svp::vision::FrameCatalog frame_catalog;
  BuildProgressSink& progress_sink;
};

void emit_progress(BuildPipelineContext& context, const ProgressEvent& event);
void emit_stage_started(BuildPipelineContext& context, ProgressStageId stage,
                        std::string message = "");
void emit_stage_completed(BuildPipelineContext& context, ProgressStageId stage,
                          std::string message = "");
void emit_stage_failed(BuildPipelineContext& context, ProgressStageId stage,
                       std::string message = "");
void emit_warning(BuildPipelineContext& context, ProgressStageId stage,
                  std::string message);
void emit_artifact_written(BuildPipelineContext& context, ProgressStageId stage,
                           std::filesystem::path artifact_path,
                           std::string message = "");
void emit_stage_progress(BuildPipelineContext& context, ProgressStageId stage,
                         std::uint64_t current, std::uint64_t total,
                         std::string unit, std::string message = "");

struct PackageSkeletonStageResult {
  bool package_written = false;
  bool validator_passes = false;
  bool validation_report_stored = false;
  int validator_exit_code = -1;
  // The validation stage's verdict on the unpublished draft. The package
  // write stage publishes only a draft that passed (RC2 §20.5.1), and
  // otherwise sets publication_refused, leaves the destination as it was,
  // and reports the draft's validator exit code.
  bool draft_validator_passes = false;
  bool publication_refused = false;
  nlohmann::json validation_report_json = nlohmann::json::object();
  std::filesystem::path package_path;
  std::filesystem::path json_output_path;
};

void write_json_file(const std::filesystem::path& output_path,
                     const nlohmann::json& value);
void write_jsonl_file(const std::filesystem::path& output_path,
                      const nlohmann::json& records);
void append_jsonl_file(const std::filesystem::path& output_path,
                       const nlohmann::json& records);
svp::media::MediaProbe load_or_run_probe(const std::string& source_path,
                                         const std::string& probe_json_path,
                                         const std::string& ffprobe_path);
bool executable_exists(const std::filesystem::path& executable_path);

void run_vision_plan_stage(BuildPipelineContext& context);
// The frames sampled for color. Throws when none decodes.
svp::vision::RealFrameSamplingResult run_foundation_color_stage(BuildPipelineContext& context);
void run_foundation_ocr_stage(BuildPipelineContext& context);
// One scan of every frame of the primary video stream, run by the build task
// `task_id`: writes its picture health (RC2 §10.8) and returns its shots.
svp::vision::shot_detection::ShotDetectionResult run_frame_scan_stage(
    BuildPipelineContext& context, std::string_view task_id);
// Writes the timeline (RC2 §12) and color (RC2 §16B.1) sections from the
// color frames and the frame scan's shots. Returns the shot boundary times it
// added to the frame plan, in ascending order.
std::vector<std::int64_t> run_timeline_stage(
    BuildPipelineContext& context, const svp::vision::RealFrameSamplingResult& color,
    const svp::vision::shot_detection::ShotDetectionResult& detection);
void print_build_progress(const BuildPipelineContext& context,
                          const PackageSkeletonStageResult& package_result);

}  // namespace svp::builder
