#pragma once

#include "svp/builder/build_outputs.hpp"
#include "svp/builder/build_participation.hpp"
#include "svp/builder/build_progress.hpp"
#include "svp/builder/build_run_report.hpp"
#include "svp/builder/progress_timeline.hpp"
#include "svp/builder/runtime_tools.hpp"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Per-command progress timeline plus the optional --run-report writer.
// The timeline origin is the moment this object is constructed, which is the
// start of the command. When a report path is given, the report is written by
// finish(); if the command unwinds by exception first, the destructor writes a
// failed report instead.
//
// With a report path, progress_sink() also carries the build's participation
// record (build_participation_sink.hpp), so the report lists this Mac and the
// workers the build considered (`workers`); the files the build left
// (`outputs`) are listed when the command names them (expect_outputs).
class CliRunTelemetry {
 public:
  CliRunTelemetry(std::string command,
                  std::shared_ptr<svp::builder::BuildProgressSink> render_sink,
                  std::filesystem::path run_report_path,
                  std::optional<svp::builder::RuntimeToolSelection> runtime_tools =
                      std::nullopt);
  ~CliRunTelemetry();

  CliRunTelemetry(const CliRunTelemetry&) = delete;
  CliRunTelemetry& operator=(const CliRunTelemetry&) = delete;

  [[nodiscard]] std::shared_ptr<svp::builder::BuildProgressSink>
  progress_sink() const;

  // Records the build's resolved thread plan in the run report.
  void record_thread_plan(
      std::optional<svp::models::ThreadPlanResolution> thread_plan);

  // The files the build may leave, with their roles: the report lists those
  // the build wrote that are there when it is written (build_outputs.hpp).
  void expect_outputs(std::vector<svp::builder::BuildOutputCandidate> candidates);

  // Another Mac coordinated the build and wrote its run report at the
  // requested path: finish() and the destructor leave that report as it is.
  void leave_report_to_other_mac() noexcept {
    run_report_path_.clear();
    recorder_.reset();
  }
  // Writes the run report (if requested) and returns the command's exit code:
  // `exit_code` unchanged, except that a successful command whose requested
  // report could not be written fails with kBuildFailedExitCode.
  [[nodiscard]] int finish(int exit_code);

 private:
  // Returns false only when a requested report could not be written.
  bool write_report(std::optional<int> exit_code) noexcept;

  std::string command_;
  std::filesystem::path run_report_path_;
  std::optional<svp::builder::RuntimeToolSelection> runtime_tools_;
  std::shared_ptr<svp::builder::BuildRunReportRecorder> recorder_;
  std::shared_ptr<svp::builder::TimestampedProgressSink> timeline_;
  std::shared_ptr<svp::builder::BuildParticipation> participation_;
  // timeline_, carrying participation_ when there is one.
  std::shared_ptr<svp::builder::BuildProgressSink> sink_;
  std::optional<svp::models::ThreadPlanResolution> thread_plan_;
  std::optional<std::vector<svp::builder::BuildOutputCandidate>> expected_outputs_;
  bool finished_ = false;
};
