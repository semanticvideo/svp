#include "signal_health/record_validation.hpp"

#include "json_schema_subset.hpp"
#include "record_file_reader.hpp"
#include "signal_health/value_shapes.hpp"

#include <algorithm>

namespace svp::validation::signal_health {
namespace {

void check_timing(const SignalHealthContext& context, const JsonLineRecord& record,
                  const std::string& target,
                  std::unordered_map<std::string, std::int64_t>& last_end_us) {
  const auto start_it = record.value.find("start_us");
  const auto end_it = record.value.find("end_us");
  if (start_it == record.value.end() || !start_it->is_number_integer() ||
      end_it == record.value.end() || !end_it->is_number_integer()) {
    return;
  }
  const std::int64_t start_us = start_it->get<std::int64_t>();
  const std::int64_t end_us = end_it->get<std::int64_t>();
  if (start_us < 0 || end_us <= start_us) {
    context.add(kCodeMediaInvalidSignalHealthTiming, record_path(record.line),
                "record has start_us >= end_us or a negative timestamp.");
  }
  const auto last = last_end_us.find(target);
  if (last != last_end_us.end() && start_us < last->second) {
    context.add(kCodeMediaInvalidSignalHealthTiming, record_path(record.line),
                "record overlaps or reorders windows for its target_id.");
  }
  last_end_us[target] = std::max(last_end_us[target], end_us);
}

void check_values(const SignalHealthContext& context, const JsonLineRecord& record,
                  std::optional<std::int64_t> channels) {
  const std::string path = record_path(record.line);
  if (const auto peak = record.value.find("sample_peak_dbfs"); peak != record.value.end()) {
    if (const std::string issue = level_issue(*peak); !issue.empty()) {
      context.add(kCodeMediaInvalidSignalHealthValue, path, "sample_peak_dbfs " + issue + ".");
    }
  }
  if (const auto dc = record.value.find("dc_offset"); dc != record.value.end()) {
    if (const std::string issue = dc_offset_issue(*dc, channels, false); !issue.empty()) {
      context.add(kCodeMediaInvalidSignalHealthValue, path, issue + ".");
    }
  }
  if (const auto correlation = record.value.find("inter_channel_correlation");
      correlation != record.value.end()) {
    if (const std::string issue = correlation_issue(*correlation, channels); !issue.empty()) {
      context.add(kCodeMediaInvalidSignalHealthValue, path, issue + ".");
    }
  }
}

void add_to_totals(const JsonLineRecord& record, RecordTotals& totals) {
  const auto count = [&record](const char* key) -> std::int64_t {
    const auto it = record.value.find(key);
    return it != record.value.end() && it->is_number_integer() ? it->get<std::int64_t>() : 0;
  };
  totals.clipped_sample_count += count("clipped_sample_count");
  totals.clip_run_count += count("clip_run_count");
  totals.click_count += count("click_count");
  const auto peak = record.value.find("sample_peak_dbfs");
  if (peak != record.value.end() && peak->is_number()) {
    const double value = peak->get<double>();
    totals.max_sample_peak_dbfs =
        totals.max_sample_peak_dbfs.has_value() ? std::max(*totals.max_sample_peak_dbfs, value)
                                                : value;
  }
}

}  // namespace

RecordTotalsByTarget check_records(const SignalHealthContext& context,
                                   const nlohmann::json& record_schema,
                                   const SummaryStreams& summary) {
  RecordTotalsByTarget totals;
  if (!context.layout.has_entry(std::string{kRecordsEntry})) {
    return totals;
  }
  const auto records =
      read_json_lines_from_package(context.package_path, std::string{kRecordsEntry});
  if (!records.has_value()) {
    context.add(kCodeMediaInvalidSignalHealthRecord, entry_path(kRecordsEntry),
                records.error_message);
    return totals;
  }

  std::unordered_map<std::string, std::int64_t> last_end_us;
  for (const auto& record : records.records) {
    const std::string path = record_path(record.line);
    for (const auto& issue : validate_json_schema_subset(record.value, record_schema)) {
      context.add(kCodeMediaInvalidSignalHealthRecord, path, issue.path + ": " + issue.message);
    }
    if (!record.value.is_object()) {
      continue;
    }

    const auto processor = record.value.find("processor_id");
    if (processor != record.value.end() && processor->is_string() &&
        context.processor_ids.has_value() &&
        !context.processor_ids->contains(processor->get<std::string>())) {
      context.add(kCodeMediaInvalidSignalHealthRecord, path,
                  "processor_id does not resolve to a processor record.");
    }

    const auto target_it = record.value.find("target_id");
    const std::string target = target_it != record.value.end() && target_it->is_string()
                                   ? target_it->get<std::string>()
                                   : std::string{};
    check_timing(context, record, target, last_end_us);

    std::optional<std::int64_t> channels;
    if (target_it != record.value.end() && target_it->is_string()) {
      if (context.stream_ids.has_value() && !context.stream_ids->contains(target)) {
        context.add(kCodeMediaInvalidSignalHealthTarget, path,
                    "target_id does not resolve to a recorded audio stream.");
      }
      if (summary.has_value()) {
        const auto stream = summary->find(target);
        if (stream == summary->end()) {
          context.add(kCodeMediaInvalidSignalHealthTarget, path,
                      "target_id has no stream in signal_health_summary.json.");
        } else {
          channels = stream->second.channels;
        }
      }
    }
    check_values(context, record, channels);
    add_to_totals(record, totals[target]);
  }
  return totals;
}

}  // namespace svp::validation::signal_health
