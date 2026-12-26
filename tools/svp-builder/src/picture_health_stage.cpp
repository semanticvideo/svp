#include "build_pipeline_internal.hpp"
#include "primary_media.hpp"
#include "processor_provenance.hpp"

#include "svp/vision/picture_health/picture_health_analysis.hpp"
#include "svp/vision/picture_health/picture_health_record_names.hpp"
#include "svp/vision/picture_health/picture_health_records.hpp"

#include <cstdint>
#include <exception>
#include <string_view>

namespace svp::builder {
namespace {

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
    emit_stage_progress(context_, ProgressStageId::picture_health,
                        static_cast<std::uint64_t>(scanned),
                        static_cast<std::uint64_t>(stated), "frames");
  }

 private:
  BuildPipelineContext& context_;
  std::size_t reported_percent_ = 0;
};

}  // namespace

void run_picture_health_stage(BuildPipelineContext& context, std::string_view task_id) {
  ScanProgressReporter reporter(context);
  picture_health::PictureHealthResult result;
  try {
    result = picture_health::analyze_picture_health(
        context.plan, context.options.ffmpeg_path,
        [&reporter](std::size_t scanned, std::size_t stated) { reporter(scanned, stated); });
  } catch (const std::exception& error) {
    emit_stage_failed(context, ProgressStageId::picture_health, error.what());
    throw;
  }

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
  if (result.status == svp::vision::dense_scan::DenseScanStatus::partial) {
    emit_warning(context, ProgressStageId::picture_health,
                 "the picture health scan stopped early: " + result.scan_error);
  }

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

}  // namespace svp::builder
