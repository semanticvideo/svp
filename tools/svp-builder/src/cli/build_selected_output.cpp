#include "build_selected_output.hpp"

#include "cli_context.hpp"
#include "cli_build_options.hpp"

#include "svp/builder/embedded_svpi_transport.hpp"
#include "svp/builder/interlace.hpp"

#include <filesystem>
#include <iostream>
#include <string>

namespace {

svp::builder::InterlaceCreateOptions make_create_options(
    const BuildCliOptions& options, const std::string& capture_source_path,
    const std::filesystem::path& output_path,
    const std::shared_ptr<svp::builder::BuildProgressSink>& progress_sink,
    const std::shared_ptr<svp::builder::BuildParticipation>& participation,
    const std::shared_ptr<svp::builder::DistributedExecution>& distributed) {
  svp::builder::InterlaceCreateOptions create =
      build_interlace_options(options, capture_source_path, output_path);
  create.progress_sink = progress_sink;
  create.participation = participation;
  create.distributed = distributed;
  return create;
}

}  // namespace

int run_selected_output_build(
    const BuildCliOptions& options, const std::string& capture_source_path,
    const std::shared_ptr<svp::builder::BuildProgressSink>& progress_sink,
    const std::shared_ptr<svp::builder::BuildParticipation>& participation,
    const std::shared_ptr<svp::builder::DistributedExecution>& distributed) {
  if (options.stop_after != "package") {
    std::cerr << "--output-format " << options.output_format
              << " requires the complete package stage\n";
    return 2;
  }
  // An embedded SVPI build checks this itself: a resumed embedding replaces
  // the output its interrupted run may have left (embedded_svpi_transport.hpp).
  const bool output_checked_by_build =
      options.output_format == "embedded-svpi" && options.resume;
  if (std::filesystem::exists(options.output_path) && !options.overwrite &&
      !output_checked_by_build) {
    std::cerr << "output already exists; pass --overwrite to replace it\n";
    return 1;
  }

  if (options.output_format == "svpi") {
    const auto result = svp::builder::interlace_create(
        make_create_options(options, capture_source_path, options.output_path, progress_sink,
                            participation, distributed));
    if (!result.success) {
      std::cerr << "SVPI build failed: " << result.error_message << "\n";
      return result.pipeline_failure == svp::builder::BuildPipelineFailure::cancelled
                 ? result.pipeline_exit_code
                 : 1;
    }
    return 0;
  }

  svp::builder::EmbeddedTransportBuildOptions build;
  build.svpi_options = make_create_options(
      options, capture_source_path, std::filesystem::path{}, progress_sink, participation, distributed);
  build.output_path = options.output_path;
  build.overwrite_output = options.overwrite;
  const auto result = svp::builder::build_embedded_svpi_transport(build);
  if (!result.success) {
    std::cerr << "embedded SVPI transport build failed: "
              << result.error_message << "\n";
    return result.pipeline_failure == svp::builder::BuildPipelineFailure::cancelled
               ? result.pipeline_exit_code
               : 1;
  }
  return 0;
}
