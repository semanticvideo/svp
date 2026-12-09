// The --run-report writer: the report of a build another Mac coordinated
// (build --coordinators) stays as it is, and a report lists this Mac and the
// files the build wrote through its progress sink.

#include "cli/cli_run_telemetry.hpp"

#include "svp/builder/build_participation_sink.hpp"
#include "svp/builder/build_pipeline.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <unistd.h>

namespace {

namespace fs = std::filesystem;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    std::exit(1);
  }
}

std::string read(const fs::path& path) {
  std::ifstream input(path);
  return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

}  // namespace

int main() {
  const fs::path dir =
      fs::temp_directory_path() / ("svp-telemetry-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir);
  const fs::path report = dir / "run-report.json";

  {
    CliRunTelemetry telemetry("build", nullptr, report);
    std::ofstream(report) << "{\"written_by\":\"the coordinating Mac\"}";
    telemetry.leave_report_to_other_mac();
    require(telemetry.finish(0) == 0, "a build another Mac coordinated succeeds");
  }
  require(read(report) == "{\"written_by\":\"the coordinating Mac\"}",
          "the other Mac's report is left as it is");

  {
    CliRunTelemetry telemetry("build", nullptr, report);
    require(telemetry.finish(0) == 0, "a local build writes its report");
  }
  require(read(report).find("the coordinating Mac") == std::string::npos,
          "a local build's report replaces the file");

  {
    const fs::path output = dir / "out.svpi";
    const fs::path stale = dir / "out.resized.mov";
    std::ofstream(output) << "sidecar";
    std::ofstream(stale) << "left by an earlier build";
    // Under --quiet (without --progress json) nothing renders progress; the
    // report is filled all the same.
    CliRunTelemetry telemetry("build", std::make_shared<svp::builder::NullBuildProgressSink>(),
                              report);
    telemetry.expect_outputs({{.path = output, .role = svp::builder::BuildOutputRole::svpi},
                              {.path = stale,
                               .role = svp::builder::BuildOutputRole::resized_media}});
    const auto sink = telemetry.progress_sink();
    // What the build and its worker fleet record through that sink.
    const auto participation = svp::builder::build_participation_of(sink);
    require(participation != nullptr, "the progress sink carries the build's participation");
    participation->worker_outcome("w1", svp::builder::MacOutcome::over_cap, {});
    sink->emit(svp::builder::make_artifact_written(svp::builder::ProgressStageId::svpi_write,
                                                   output));
    require(telemetry.finish(0) == 0, "the report is written");
    const auto written = nlohmann::json::parse(read(report));
    require(written.at("workers").size() == 2 &&
                written.at("workers").at(0).at("this_mac") == true &&
                written.at("workers").at(1).at("pairing_id") == "w1" &&
                written.at("workers").at(1).at("outcome") == "over_cap",
            "the report lists this Mac first and every worker the build considered");
    require(written.at("outputs").size() == 1, "only the file the build wrote is an output");
    require(written.at("outputs").at(0).at("path") == fs::absolute(output).lexically_normal().string() &&
                written.at("outputs").at(0).at("role") == "svpi" &&
                written.at("outputs").at(0).at("bytes") == fs::file_size(output),
            "the output's path, role, and size");
  }

  fs::remove_all(dir);
  std::cout << "cli run telemetry tests passed\n";
  return 0;
}
