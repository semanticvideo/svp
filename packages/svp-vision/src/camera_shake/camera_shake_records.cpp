#include "svp/vision/camera_shake/camera_shake_records.hpp"

#include "svp/media/canonical_timing.hpp"
#include "svp/vision/camera_shake/camera_shake_policy.hpp"
#include "svp/vision/camera_shake/camera_shake_record_names.hpp"
#include "svp/vision/dense_scan/dense_scan_policy.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>

namespace svp::vision::camera_shake {
namespace {

// Measured values are written to a millionth: a millionth of the picture
// width is far below the tracking precision, and the text no longer depends
// on the last bits of a floating-point sum.
constexpr double kMeasurementScale = 1'000'000.0;
// Digits of the span number in a span ID.
constexpr int kSpanIdDigits = 8;

double rounded(double value) { return std::round(value * kMeasurementScale) / kMeasurementScale; }

nlohmann::json rounded_or_null(const std::optional<double>& value) {
  return value ? nlohmann::json(rounded(*value)) : nlohmann::json(nullptr);
}

std::string span_id(std::size_t ordinal) {
  std::ostringstream id;
  id << kSpanIdPrefix << std::setw(kSpanIdDigits) << std::setfill('0') << ordinal;
  return id.str();
}

std::string_view status_name(dense_scan::DenseScanStatus status) {
  return status == dense_scan::DenseScanStatus::complete ? "complete" : "partial";
}

nlohmann::json optional_time(const std::optional<picture_health::FrameInterval>& coverage,
                             bool end) {
  if (!coverage) return nullptr;
  return end ? coverage->end_us : coverage->start_us;
}

nlohmann::json scan_json(const CameraShakeResult& result) {
  return {
      {"policy_version", dense_scan::kDenseScanPolicyVersion},
      {"raster_width", dense_scan::kMotionRasterWidth},
      {"raster_height", dense_scan::kMotionRasterHeight},
      {"pixel_format", dense_scan::kMotionPixelFormat},
      {"scale_algorithm", dense_scan::kScaleAlgorithm},
      {"status", status_name(result.status)},
      {"frames_decoded", result.frames_decoded},
      {"frames_timed", result.frames_timed},
      {"start_us", optional_time(result.coverage, false)},
      {"end_us", optional_time(result.coverage, true)},
  };
}

nlohmann::json jitter_json(const ShakeSpan& span) {
  return {
      {"rms_x", rounded(span.rms_x)},
      {"rms_y", rounded(span.rms_y)},
      {"peak_x", rounded(span.peak_x)},
      {"peak_y", rounded(span.peak_y)},
      {"rms_arcmin", rounded(span.rms_arcmin)},
      {"peak_arcmin", rounded(span.peak_arcmin)},
      {"window_rms_arcmin_min", rounded(span.window_rms_arcmin_min)},
      {"window_rms_arcmin_max", rounded(span.window_rms_arcmin_max)},
      {"dominant_frequency_hz", rounded_or_null(span.dominant_frequency_hz)},
      {"mean_frequency_hz", rounded_or_null(span.mean_frequency_hz)},
  };
}

}  // namespace

std::vector<nlohmann::json> camera_shake_records(const CameraShakeResult& result,
                                                 std::string_view target_id) {
  std::vector<nlohmann::json> records;
  records.reserve(result.spans.size());
  for (const ShakeSpan& span : result.spans) {
    records.push_back({
        {"id", span_id(records.size() + 1)},
        {"start_us", span.start_us},
        {"end_us", span.end_us},
        {"start_sec", media::microseconds_to_seconds_string(span.start_us)},
        {"end_sec", media::microseconds_to_seconds_string(span.end_us)},
        {"target_type", kTargetType},
        {"target_id", target_id},
        {"frame_count", span.frame_count},
        {"exceeds_limit", span.exceeds_limit},
        {"measured_share", rounded(span.measured_share)},
        {"jitter", jitter_json(span)},
        {"processor_id", kProcessorId},
    });
  }
  return records;
}

nlohmann::json camera_shake_summary(const CameraShakeResult& result, std::string_view target_id) {
  std::size_t exceeding = 0;
  std::int64_t exceeding_us = 0;
  double window_rms_max = 0.0;
  for (const ShakeSpan& span : result.spans) {
    if (span.exceeds_limit) {
      ++exceeding;
      exceeding_us += span.end_us - span.start_us;
    }
    window_rms_max = std::max(window_rms_max, span.window_rms_arcmin_max);
  }
  return {
      {"schema_version", kSummarySchemaVersion},
      {"target_type", kTargetType},
      {"target_id", target_id},
      {"scan", scan_json(result)},
      {"policy", policy_to_json()},
      {"display_aspect_ratio", rounded(result.display_aspect_ratio)},
      {"background_span_frames", result.background_span_frames},
      {"frames_measured", result.frames_measured},
      {"frame_pairs_measured", result.pairs_measured},
      {"frame_pairs_filled", result.pairs_filled},
      {"span_counts",
       {{"within_limit", result.spans.size() - exceeding}, {"exceeds_limit", exceeding}}},
      {"exceeds_limit_us", exceeding_us},
      {"window_rms_arcmin_max", rounded(window_rms_max)},
      {"processor_id", kProcessorId},
  };
}

nlohmann::json camera_shake_processor_record(const CameraShakeResult& result,
                                             std::string_view input_ref,
                                             std::string_view task_id) {
  return {
      {"id", kProcessorId},
      {"name", "Dense scan camera shake"},
      {"version", kPolicyVersion},
      {"input_refs", {input_ref}},
      {"output_refs", {kCameraShakeEntry, kCameraShakeSummaryEntry}},
      {"model_refs", nlohmann::json::array()},
      {"task_ids", {task_id}},
      {"runtime", "ffmpeg_cli+opencv"},
      {"execution_provider", "cpu"},
      {"scan", scan_json(result)},
      {"policy", policy_to_json()},
  };
}

}  // namespace svp::vision::camera_shake
