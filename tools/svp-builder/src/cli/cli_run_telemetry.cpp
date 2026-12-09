#include "cli_run_telemetry.hpp"

#include "svp/builder/build_participation_sink.hpp"
#include "svp/builder/build_pipeline.hpp"

#include <exception>
#include <iostream>
#include <utility>
#include <vector>

CliRunTelemetry::CliRunTelemetry(
    std::string command,
    std::shared_ptr<svp::builder::BuildProgressSink> render_sink,
    std::filesystem::path run_report_path,
    std::optional<svp::builder::RuntimeToolSelection> runtime_tools)
    : command_(std::move(command)),
      run_report_path_(std::move(run_report_path)),
      runtime_tools_(std::move(runtime_tools)) {
  std::vector<std::shared_ptr<svp::builder::BuildProgressSink>> downstream{
      std::move(render_sink)};
  if (!run_report_path_.empty()) {
    recorder_ = std::make_shared<svp::builder::BuildRunReportRecorder>();
    downstream.push_back(recorder_);
  }
  timeline_ = svp::builder::make_timestamped_progress_sink(std::move(downstream));
  sink_ = timeline_;
  if (recorder_) {
    participation_ = std::make_shared<svp::builder::BuildParticipation>();
    sink_ = std::make_shared<svp::builder::ParticipationCarryingSink>(timeline_, participation_);
  }
}

CliRunTelemetry::~CliRunTelemetry() {
  if (!finished_) write_report(std::nullopt);
}

std::shared_ptr<svp::builder::BuildProgressSink>
CliRunTelemetry::progress_sink() const {
  return sink_;
}

void CliRunTelemetry::record_thread_plan(
    std::optional<svp::models::ThreadPlanResolution> thread_plan) {
  thread_plan_ = std::move(thread_plan);
}

void CliRunTelemetry::expect_outputs(
    std::vector<svp::builder::BuildOutputCandidate> candidates) {
  expected_outputs_ = std::move(candidates);
}

int CliRunTelemetry::finish(int exit_code) {
  finished_ = true;
  const bool report_written = write_report(exit_code);
  if (exit_code == 0 && !report_written) {
    return svp::builder::kBuildFailedExitCode;
  }
  return exit_code;
}

bool CliRunTelemetry::write_report(std::optional<int> exit_code) noexcept {
  if (!recorder_) return true;
  try {
    svp::builder::BuildRunSummary summary{
        .command = command_,
        .exit_code = exit_code,
        .total_wall_ms = timeline_->elapsed_ms(),
        .event_count = timeline_->emitted_count(),
        .final_resources = svp::builder::sample_process_resources(),
        .thread_plan = thread_plan_,
        .runtime_tools = runtime_tools_,
        .workers = participation_ ? participation_->macs()
                                  : std::vector<svp::builder::MacParticipation>{},
        .outputs = std::nullopt,
    };
    if (expected_outputs_) {
      summary.outputs = svp::builder::collect_build_outputs(*expected_outputs_,
                                                            recorder_->written_artifacts());
    }
    svp::builder::write_build_run_report(run_report_path_, *recorder_, summary);
    return true;
  } catch (const std::exception& error) {
    std::cerr << "svp-builder: " << error.what() << "\n";
    return false;
  }
}
