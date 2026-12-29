#include "svp/audio/signal_health_records.hpp"

#include "svp/audio/signal_health_policy.hpp"
#include "svp/media/canonical_timing.hpp"

#include <nlohmann/json.hpp>

#include <iomanip>
#include <sstream>
#include <string>

namespace svp::audio {
namespace {

namespace policy = signal_health_policy;

std::string signal_health_id(std::int64_t index) {
  std::ostringstream output;
  output << "health_" << std::setw(8) << std::setfill('0') << index;
  return output.str();
}

nlohmann::json optional_number(const std::optional<double>& value) {
  return value.has_value() ? nlohmann::json(*value) : nlohmann::json(nullptr);
}

nlohmann::json optional_numbers(const std::vector<std::optional<double>>& values) {
  nlohmann::json array = nlohmann::json::array();
  for (const std::optional<double>& value : values) {
    array.push_back(optional_number(value));
  }
  return array;
}

nlohmann::json correlations_to_json(const ChannelPairCorrelations& correlations) {
  return correlations.has_value() ? optional_numbers(*correlations)
                                  : nlohmann::json(nullptr);
}

}  // namespace

nlohmann::json signal_health_detector_policy_to_json() {
  return {
      {"policy_version", policy::kPolicyVersion},
      {"clip_level_dbfs", policy::kClipLevelDbfs},
      {"clip_min_run_samples", policy::kClipMinimumRunSamples},
      {"click_guard_samples", policy::kClickGuardSamples},
      {"click_background_span_us", policy::kClickBackgroundSpanUs},
      {"click_threshold_db", policy::kClickThresholdDb},
      {"click_min_level_dbfs", policy::kClickMinimumLevelDbfs},
      {"edge_duration_us", policy::kEdgeDurationUs},
  };
}

nlohmann::json signal_health_window_record_to_json(
    const SignalHealthWindowRecord& record,
    std::string_view target_id,
    std::string_view processor_id) {
  return {
      {"id", signal_health_id(record.index)},
      {"start_us", record.start_us},
      {"end_us", record.end_us},
      {"start_sec", svp::media::microseconds_to_seconds_string(record.start_us)},
      {"end_sec", svp::media::microseconds_to_seconds_string(record.end_us)},
      {"target_type", "audio_stream"},
      {"target_id", target_id},
      {"sample_peak_dbfs", optional_number(record.sample_peak_dbfs)},
      {"clipped_sample_count", record.clipped_sample_count},
      {"clip_run_count", record.clip_run_count},
      {"click_count", record.click_count},
      {"dc_offset", optional_numbers(record.dc_offset)},
      {"inter_channel_correlation",
       correlations_to_json(record.inter_channel_correlation)},
      {"processor_id", processor_id},
  };
}

nlohmann::json signal_health_summary_to_json(
    const std::vector<SignalHealthStreamSummary>& streams,
    std::string_view processor_id) {
  nlohmann::json stream_entries = nlohmann::json::array();
  for (const SignalHealthStreamSummary& stream : streams) {
    stream_entries.push_back({
        {"target_id", stream.target_id},
        {"sample_peak_dbfs", optional_number(stream.sample_peak_dbfs)},
        {"clipped_sample_count", stream.clipped_sample_count},
        {"clip_run_count", stream.clip_run_count},
        {"click_count", stream.click_count},
        {"dc_offset", optional_numbers(stream.dc_offset)},
        {"inter_channel_correlation",
         correlations_to_json(stream.inter_channel_correlation)},
        {"start_edge_peak_dbfs", optional_number(stream.start_edge_peak_dbfs)},
        {"end_edge_peak_dbfs", optional_number(stream.end_edge_peak_dbfs)},
        {"channels", stream.channels},
        {"sample_rate", stream.sample_rate},
    });
  }

  return {
      {"schema_version", "svp-signal-health-summary-v1"},
      {"window_us", policy::kWindowDurationUs},
      {"detector_policy", signal_health_detector_policy_to_json()},
      {"streams", std::move(stream_entries)},
      {"processor_id", processor_id},
  };
}

}  // namespace svp::audio
