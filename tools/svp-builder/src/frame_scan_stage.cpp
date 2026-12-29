#include "build_pipeline_internal.hpp"
#include "primary_media.hpp"
#include "processor_provenance.hpp"

#include "svp/vision/camera_shake/camera_shake_record_names.hpp"
#include "svp/vision/camera_shake/camera_shake_records.hpp"
#include "svp/vision/every_frame_analysis.hpp"
#include "svp/vision/picture_health/picture_health_record_names.hpp"
#include "svp/vision/picture_health/picture_health_records.hpp"

#include <cstdint>
#include <exception>
#include <string_view>

namespace svp::builder {
namespace {

namespace camera_shake = svp::vision::camera_shake;
namespace picture_health = svp::vision::picture_health;

// Reports scan progress once per whole percent of the stated frame count, so
// a long source does not send an event for every frame.
class ScanProgressReporter {
 public:
  explicit ScanProgressReporter(BuildPipelineContext& context) : context_(context) {}

  void operator()(std::size_t scanned, std::size_t stated) {
    constexpr std::size_t kPercent = 100;
    if (stated == 0 || scanned > stated) return;
    const std::size_t percent = scanned * kPercent / stated;
    if (percent == reported_percent_) return;
    reported_percent_ = percent;
    emit_stage_progress(context_, ProgressStageId::frame_scan,
                        static_cast<std::uint64_t>(scanned),
                        static_cast<std::uint64_t>(stated), "frames");
  }

 private:
  BuildPipelineContext& context_;
  std::size_t reported_percent_ = 0;
};

void write_picture_health(BuildPipelineContext& context, std::string_view task_id,
                          const picture_health::PictureHealthResult& result) {
  const std::string& target_id = context.plan.primary_video_stream.id;
  const std::filesystem::path records_path =
      context.staging_dir / picture_health::kPictureHealthEntry;
  const std::filesystem::path summary_path =
      context.staging_dir / picture_health::kPictureHealthSummaryEntry;
  nlohmann::json records = nlohmann::json::array();
  for (nlohmann::json& record : picture_health::picture_health_records(result, target_id)) {
    records.push_back(std::move(record));
  }
  write_jsonl_file(records_path, records);
  write_json_file(summary_path, picture_health::picture_health_summary(result, target_id));
  write_stage_processor_fragment(
      context.staging_dir, processor_fragment::kPictureHealth,
      {picture_health::picture_health_processor_record(result, primary_media_ref(), task_id)});

  context.output["picture_health"] = {
      {"frames_decoded", result.frames_decoded},
      {"frames_timed", result.frames_timed},
      {"spans_written", records.size()},
      {"scan_error", result.scan_error},
      {"staging_paths",
       {{"picture_health_jsonl", records_path.string()},
        {"picture_health_summary_json", summary_path.string()}}},
  };
}

void write_camera_shake(BuildPipelineContext& context, std::string_view task_id,
                        const camera_shake::CameraShakeResult& result) {
  const std::string& target_id = context.plan.primary_video_stream.id;
  const std::filesystem::path records_path =
      context.staging_dir / camera_shake::kCameraShakeEntry;
  const std::filesystem::path summary_path =
      context.staging_dir / camera_shake::kCameraShakeSummaryEntry;
  nlohmann::json records = nlohmann::json::array();
  for (nlohmann::json& record : camera_shake::camera_shake_records(result, target_id)) {
    records.push_back(std::move(record));
  }
  write_jsonl_file(records_path, records);
  write_json_file(summary_path, camera_shake::camera_shake_summary(result, target_id));
  write_stage_processor_fragment(
      context.staging_dir, processor_fragment::kCameraShake,
      {camera_shake::camera_shake_processor_record(result, primary_media_ref(), task_id)});

  context.output["camera_shake"] = {
      {"frames_measured", result.frames_measured},
      {"spans_written", records.size()},
      {"staging_paths",
       {{"camera_shake_jsonl", records_path.string()},
        {"camera_shake_summary_json", summary_path.string()}}},
  };
}

}  // namespace

svp::vision::shot_detection::ShotDetectionResult run_frame_scan_stage(
    BuildPipelineContext& context, std::string_view task_id) {
  ScanProgressReporter reporter(context);
  svp::vision::EveryFrameAnalysis analysis;
  try {
    analysis = svp::vision::analyze_every_frame(
        context.plan, context.options.ffmpeg_path,
        [&reporter](std::size_t scanned, std::size_t stated) { reporter(scanned, stated); });
  } catch (const std::exception& error) {
    emit_stage_failed(context, ProgressStageId::frame_scan, error.what());
    throw;
  }

  write_picture_health(context, task_id, analysis.picture_health);
  write_camera_shake(context, task_id, analysis.camera_shake);
  if (analysis.picture_health.status == svp::vision::dense_scan::DenseScanStatus::partial) {
    emit_warning(context, ProgressStageId::frame_scan,
                 "the frame scan stopped early: " + analysis.picture_health.scan_error);
  }
  context.output["shot_detection"] = {{"shots_detected", analysis.shots.shots.size()}};
  return std::move(analysis.shots);
}

}  // namespace svp::builder
