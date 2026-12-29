#include "svp/vision/picture_health/picture_health_records.hpp"

#include "svp/media/canonical_timing.hpp"
#include "svp/vision/dense_scan/dense_scan_policy.hpp"
#include "svp/vision/picture_health/picture_health_policy.hpp"
#include "svp/vision/picture_health/picture_health_record_names.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <string>

namespace svp::vision::picture_health {
namespace {

// Measured values are written to a millionth: three orders of magnitude finer
// than one 8-bit code step (1/255), so no measured difference is lost, while
// the text no longer depends on the last bits of a floating-point sum.
constexpr double kMeasurementScale = 1'000'000.0;
// Digits of the span number in a span ID.
constexpr int kSpanIdDigits = 8;

double rounded(double value) { return std::round(value * kMeasurementScale) / kMeasurementScale; }

nlohmann::json rounded_values(const nlohmann::json& measurements) {
  nlohmann::json values = nlohmann::json::object();
  for (const auto& [name, value] : measurements.items()) {
    values[name] = value.is_number_float() ? nlohmann::json(rounded(value.get<double>())) : value;
  }
  return values;
}

std::string span_id(std::size_t ordinal) {
  std::ostringstream id;
  id << kSpanIdPrefix << std::setw(kSpanIdDigits) << std::setfill('0') << ordinal;
  return id.str();
}

std::string_view status_name(dense_scan::DenseScanStatus status) {
  return status == dense_scan::DenseScanStatus::complete ? "complete" : "partial";
}

nlohmann::json optional_time(const std::optional<FrameInterval>& coverage, bool end) {
  if (!coverage) return nullptr;
  return end ? coverage->end_us : coverage->start_us;
}

nlohmann::json scan_json(const PictureHealthResult& result) {
  return {
      {"policy_version", dense_scan::kDenseScanPolicyVersion},
      {"raster_width", dense_scan::kRasterWidth},
      {"raster_height", dense_scan::kRasterHeight},
      {"pixel_format", dense_scan::kPixelFormat},
      {"scale_algorithm", dense_scan::kScaleAlgorithm},
      {"status", status_name(result.status)},
      {"frames_decoded", result.frames_decoded},
      {"frames_timed", result.frames_timed},
      {"frames_stated", result.frames_stated ? nlohmann::json(*result.frames_stated) : nullptr},
      {"start_us", optional_time(result.coverage, false)},
      {"end_us", optional_time(result.coverage, true)},
      {"flash_coincidence_frames", result.flash_coincidence_frames},
  };
}

}  // namespace

std::vector<nlohmann::json> picture_health_records(const PictureHealthResult& result,
                                                   std::string_view target_id) {
  std::vector<nlohmann::json> records;
  records.reserve(result.spans.size());
  for (const PictureSpan& span : result.spans) {
    records.push_back({
        {"id", span_id(records.size() + 1)},
        {"start_us", span.start_us},
        {"end_us", span.end_us},
        {"start_sec", media::microseconds_to_seconds_string(span.start_us)},
        {"end_sec", media::microseconds_to_seconds_string(span.end_us)},
        {"target_type", kTargetType},
        {"target_id", target_id},
        {"kind", span_kind_name(span.kind)},
        {"frame_count", span.frame_count},
        {"starts_at_head", span.starts_at_head},
        {"ends_at_tail", span.ends_at_tail},
        {"luma_mean", rounded(span.luma_mean)},
        {"measurements", rounded_values(span.measurements)},
        {"processor_id", kProcessorId},
    });
  }
  return records;
}

nlohmann::json picture_health_summary(const PictureHealthResult& result,
                                      std::string_view target_id) {
  nlohmann::json counts = nlohmann::json::object();
  for (const std::string_view kind : kSpanKindNames) counts[std::string(kind)] = 0;
  for (const PictureSpan& span : result.spans) {
    counts[std::string(span_kind_name(span.kind))] =
        counts[std::string(span_kind_name(span.kind))].get<std::size_t>() + 1;
  }
  return {
      {"schema_version", kSummarySchemaVersion},
      {"target_type", kTargetType},
      {"target_id", target_id},
      {"scan", scan_json(result)},
      {"policy", policy_to_json()},
      {"luma_mean", rounded(result.luma_mean)},
      {"luma_min", rounded(result.luma_min)},
      {"luma_max", rounded(result.luma_max)},
      {"flash_transition_count", result.flash_transitions},
      {"span_counts", counts},
      {"processor_id", kProcessorId},
  };
}

nlohmann::json picture_health_processor_record(const PictureHealthResult& result,
                                               std::string_view input_ref,
                                               std::string_view task_id) {
  return {
      {"id", kProcessorId},
      {"name", "Dense scan picture health"},
      {"version", kPolicyVersion},
      {"input_refs", {input_ref}},
      {"output_refs", {kPictureHealthEntry, kPictureHealthSummaryEntry}},
      {"model_refs", nlohmann::json::array()},
      {"task_ids", {task_id}},
      {"runtime", "ffmpeg_cli"},
      {"execution_provider", "cpu"},
      {"measurement_standard", "WCAG 2.3.1 general flash threshold"},
      {"scan", scan_json(result)},
      {"policy", policy_to_json()},
  };
}

}  // namespace svp::vision::picture_health
