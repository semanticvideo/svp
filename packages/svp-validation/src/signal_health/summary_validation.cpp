#include "signal_health/summary_validation.hpp"

#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"
#include "signal_health/value_shapes.hpp"

#include <unordered_map>

namespace svp::validation::signal_health {
namespace {

std::optional<std::int64_t> integer_field(const nlohmann::json& object, std::string_view key) {
  const auto it = object.find(std::string{key});
  if (it == object.end() || !it->is_number_integer()) {
    return std::nullopt;
  }
  return it->get<std::int64_t>();
}

SummaryStream check_stream(const SignalHealthContext& context, const nlohmann::json& stream,
                           std::optional<std::int64_t> clip_min_run_samples) {
  const std::string path = entry_path(kSummaryEntry);
  const std::string target = stream.value("target_id", std::string{});
  SummaryStream facts;
  facts.channels = integer_field(stream, "channels");
  if (facts.channels.has_value() && *facts.channels < 1) {
    facts.channels.reset();
  }
  facts.clipped_sample_count = integer_field(stream, "clipped_sample_count");
  facts.clip_run_count = integer_field(stream, "clip_run_count");
  facts.click_count = integer_field(stream, "click_count");

  for (const char* key : {"sample_peak_dbfs", "start_edge_peak_dbfs", "end_edge_peak_dbfs"}) {
    const auto it = stream.find(key);
    if (it == stream.end()) {
      continue;
    }
    if (const std::string issue = level_issue(*it); !issue.empty()) {
      context.add(kCodeMediaInvalidSignalHealthValue, path,
                  target + " " + key + " " + issue + ".");
    }
  }
  if (const auto peak = stream.find("sample_peak_dbfs"); peak != stream.end()) {
    facts.sample_peak_is_null = peak->is_null();
    if (peak->is_number()) {
      facts.sample_peak_dbfs = peak->get<double>();
    }
  }
  if (const auto dc = stream.find("dc_offset"); dc != stream.end()) {
    if (const std::string issue = dc_offset_issue(*dc, facts.channels, true); !issue.empty()) {
      context.add(kCodeMediaInvalidSignalHealthValue, path, target + " " + issue + ".");
    }
  }
  if (const auto correlation = stream.find("inter_channel_correlation");
      correlation != stream.end()) {
    if (const std::string issue = correlation_issue(*correlation, facts.channels);
        !issue.empty()) {
      context.add(kCodeMediaInvalidSignalHealthValue, path, target + " " + issue + ".");
    }
  }
  if (clip_min_run_samples.has_value() && facts.clip_run_count.has_value() &&
      facts.clipped_sample_count.has_value() &&
      *facts.clipped_sample_count < *facts.clip_run_count * *clip_min_run_samples) {
    context.add(kCodeMediaInvalidSignalHealthSummary, path,
                target + " clipped_sample_count is smaller than clip_run_count runs of "
                         "clip_min_run_samples.");
  }
  return facts;
}

}  // namespace

SummaryStreams check_summary(const SignalHealthContext& context,
                             const nlohmann::json& summary_schema) {
  if (!context.layout.has_entry(std::string{kSummaryEntry})) {
    return std::nullopt;
  }
  const std::string path = entry_path(kSummaryEntry);
  const auto summary = read_json_from_package(context.package_path, std::string{kSummaryEntry});
  if (!summary.has_value()) {
    context.add(kCodeMediaInvalidSignalHealthSummary, path, summary.error_message);
    return std::nullopt;
  }
  for (const auto& issue : validate_json_schema_subset(summary.value, summary_schema)) {
    context.add(kCodeMediaInvalidSignalHealthSummary, path, issue.path + ": " + issue.message);
  }
  if (!summary.value.is_object()) {
    return std::nullopt;
  }

  const auto processor = summary.value.find("processor_id");
  if (processor != summary.value.end() && processor->is_string() &&
      context.processor_ids.has_value() &&
      !context.processor_ids->contains(processor->get<std::string>())) {
    context.add(kCodeMediaInvalidSignalHealthSummary, path,
                "processor_id does not resolve to a processor record.");
  }

  std::optional<std::int64_t> clip_min_run_samples;
  if (const auto policy = summary.value.find("detector_policy");
      policy != summary.value.end() && policy->is_object()) {
    clip_min_run_samples = integer_field(*policy, "clip_min_run_samples");
  }

  std::unordered_map<std::string, SummaryStream> streams;
  const auto streams_it = summary.value.find("streams");
  if (streams_it == summary.value.end() || !streams_it->is_array()) {
    return streams;
  }
  for (const nlohmann::json& stream : *streams_it) {
    if (!stream.is_object()) {
      continue;
    }
    const auto id = stream.find("target_id");
    if (id == stream.end() || !id->is_string()) {
      continue;
    }
    const std::string target = id->get<std::string>();
    if (context.stream_ids.has_value() && !context.stream_ids->contains(target)) {
      context.add(kCodeMediaInvalidSignalHealthTarget, path,
                  "stream " + target + " does not resolve to a recorded audio stream.");
    }
    SummaryStream facts = check_stream(context, stream, clip_min_run_samples);
    if (!streams.emplace(target, facts).second) {
      context.add(kCodeMediaInvalidSignalHealthSummary, path,
                  "stream " + target + " appears more than once.");
    }
  }
  if (context.stream_ids.has_value()) {
    for (const std::string& id : *context.stream_ids) {
      if (!streams.contains(id)) {
        context.add(kCodeMediaInvalidSignalHealthSummary, path,
                    "recorded audio stream " + id + " has no summary stream.");
      }
    }
  }
  return streams;
}

void check_summary_covers_records(const SignalHealthContext& context,
                                  const SummaryStreams& summary,
                                  const RecordTotalsByTarget& totals) {
  if (!summary.has_value()) {
    return;
  }
  const std::string path = entry_path(kSummaryEntry);
  for (const auto& [target, records] : totals) {
    const auto it = summary->find(target);
    if (it == summary->end()) {
      continue;
    }
    const SummaryStream& stream = it->second;
    if (records.max_sample_peak_dbfs.has_value() &&
        ((stream.sample_peak_is_null) ||
         (stream.sample_peak_dbfs.has_value() &&
          *stream.sample_peak_dbfs < *records.max_sample_peak_dbfs))) {
      context.add(kCodeMediaInvalidSignalHealthSummary, path,
                  target + " sample_peak_dbfs is below a window record's peak.");
    }
    const auto below = [](const std::optional<std::int64_t>& total, std::int64_t sum) {
      return total.has_value() && *total < sum;
    };
    if (below(stream.clipped_sample_count, records.clipped_sample_count) ||
        below(stream.clip_run_count, records.clip_run_count) ||
        below(stream.click_count, records.click_count)) {
      context.add(kCodeMediaInvalidSignalHealthSummary, path,
                  target + " counts are smaller than the sum of its window records.");
    }
  }
}

}  // namespace svp::validation::signal_health
