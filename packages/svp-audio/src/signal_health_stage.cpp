#include "signal_health_stage.hpp"

#include "staged_audio_files.hpp"
#include "svp/audio/signal_health_analyzer.hpp"
#include "svp/audio/signal_health_records.hpp"

#include <nlohmann/json.hpp>

#include <exception>
#include <string>
#include <utility>
#include <vector>

namespace svp::audio {

AudioDerivedArtifactRun stage_signal_health_artifact(
    const AudioExtractionPlan& plan, const std::filesystem::path& staging_root) {
  const SignalHealthArtifactPlan& layer = plan.signal_health;
  AudioDerivedArtifactRun artifact;
  artifact.task_id = layer.task_id;
  artifact.output_ref = layer.output_ref;
  if (!is_safe_output_ref(artifact.output_ref) ||
      !is_safe_output_ref(layer.summary_output_ref)) {
    artifact.skipped_reason =
        "signal health output_ref or summary_output_ref is not a safe relative package path";
    return artifact;
  }
  for (const LoudnessStreamTarget& target : layer.targets) {
    if (!is_safe_output_ref(target.input_ref)) {
      artifact.skipped_reason =
          "signal health target input_ref is not a safe relative package path";
      return artifact;
    }
  }

  if (!plan.ffmpeg_available) {
    artifact.skipped_reason = "ffmpeg is not available";
    return artifact;
  }

  std::vector<nlohmann::json> json_records;
  std::vector<SignalHealthStreamSummary> stream_summaries;
  std::int64_t ordinal = 0;

  for (const LoudnessStreamTarget& target : layer.targets) {
    const std::filesystem::path input_path =
        staged_path_for_ref(staging_root, target.input_ref);
    if (!std::filesystem::exists(input_path)) {
      artifact.skipped_reason = "staged input is missing for target " +
                                target.source_audio_stream_id;
      return artifact;
    }
    try {
      SignalHealthMeasurement measurement = measure_signal_health(
          plan.ffmpeg_path, input_path, target.stream_start_us,
          target.sample_rate, target.channels, target.source_audio_stream_id);
      for (SignalHealthWindowRecord& record : measurement.windows) {
        record.index = ordinal++;
        json_records.push_back(signal_health_window_record_to_json(
            record, target.source_audio_stream_id, layer.processor_id));
      }
      stream_summaries.push_back(std::move(measurement.summary));
    } catch (const std::exception& error) {
      artifact.skipped_reason = "signal health measurement failed for target " +
                                target.source_audio_stream_id + ": " +
                                error.what();
      return artifact;
    }
  }

  artifact.staged_output_path = staged_path_for_ref(staging_root, artifact.output_ref);
  try {
    write_jsonl_file(artifact.staged_output_path, json_records);
    write_json_file(staged_path_for_ref(staging_root, layer.summary_output_ref),
                    signal_health_summary_to_json(stream_summaries, layer.processor_id));
    artifact.written = true;
  } catch (const std::exception& error) {
    artifact.skipped_reason = error.what();
  }
  return artifact;
}

nlohmann::json signal_health_processor_record(const AudioExtractionPlan& plan,
                                              const AudioExtractionRun& run) {
  nlohmann::json input_refs = nlohmann::json::array();
  for (const AudioExtractionCommandRun& command_run : run.original_streams) {
    if (command_run.success) {
      input_refs.push_back(command_run.output_ref);
    }
  }

  return {
      {"id", plan.signal_health.processor_id},
      {"name", "Audio signal health measurement"},
      {"version", "foundation"},
      {"input_refs", input_refs},
      {"output_refs",
       {plan.signal_health.output_ref, plan.signal_health.summary_output_ref}},
      {"model_refs", nlohmann::json::array()},
      {"task_ids", {plan.signal_health.task_id}},
      {"runtime", "native"},
      {"execution_provider", "cpu"},
      {"window_duration_us", plan.signal_health.window_duration_us},
      {"detector_policy", signal_health_detector_policy_to_json()},
      {"foundation_status", run.signal_health_written ? "staged" : "planned"},
      {"completed", run.signal_health_written},
  };
}

}  // namespace svp::audio
