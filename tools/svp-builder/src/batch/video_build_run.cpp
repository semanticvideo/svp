#include "video_build_run.hpp"
#include "video_build_run_options.hpp"
#include "validation_error_text.hpp"

#include "svp/builder/embedded_svpi_transport.hpp"
#include "svp/builder/interlace.hpp"
#include "svp/models/thread_plan.hpp"

#include <system_error>

namespace svp::builder::batch {
namespace {

VideoBuildRunResult run_svp(const VideoBuildRunOptions& options) {
  const BuildPipelineOptions pipeline = video_build_pipeline_options(options);
  const BuildPipelineResult result = BuildPipeline{}.run(pipeline);
  return VideoBuildRunResult{
      .success = result.exit_code == 0,
      .error_message = svp_build_error_message(result),
      .cancelled = result.failure == BuildPipelineFailure::cancelled,
      .thread_plan = result.thread_plan};
}

}  // namespace

std::string svp_build_error_message(const BuildPipelineResult& result) {
  if (result.exit_code == 0) {
    return {};
  }
  const std::string reason =
      result.error_message.empty()
          ? "the build exited with status " + std::to_string(result.exit_code)
          : result.error_message;
  return reason + validation_errors_text(result.validation_errors);
}

VideoBuildRunResult run_video_build(const VideoBuildRunOptions& options) {
  std::error_code error;
  if (std::filesystem::exists(options.output_path, error) && !options.overwrite_output) {
    return VideoBuildRunResult{.success = false,
                               .error_message = "output already exists: " +
                                                options.output_path.string()};
  }
  switch (options.parameters.output_format) {
    case VideoOutputFormat::svp:
      return run_svp(options);
    case VideoOutputFormat::svpi: {
      InterlaceCreateOptions create = video_build_interlace_options(options, options.output_path);
      create.journal_mode = RecoveryJournalMode::fresh;
      const InterlaceCreateResult result = interlace_create(create);
      return VideoBuildRunResult{
          .success = result.success,
          .error_message = result.error_message,
          .cancelled = result.pipeline_failure == BuildPipelineFailure::cancelled,
          .thread_plan = result.thread_plan};
    }
    case VideoOutputFormat::embedded_svpi: {
      EmbeddedTransportBuildOptions build;
      build.svpi_options = video_build_interlace_options(options, std::filesystem::path{});
      build.svpi_options.journal_mode = RecoveryJournalMode::fresh;
      build.output_path = options.output_path;
      build.overwrite_output = options.overwrite_output;
      const EmbeddedTransportBuildResult result = build_embedded_svpi_transport(build);
      // A refused SVPI's errors are already in the message; these are the
      // embedding's own.
      return VideoBuildRunResult{
          .success = result.success,
          .error_message = result.success
                               ? std::string()
                               : result.error_message +
                                     validation_errors_text(result.validation_report.errors),
          .cancelled = result.pipeline_failure == BuildPipelineFailure::cancelled,
          .thread_plan = std::nullopt};
    }
  }
  return VideoBuildRunResult{.success = false, .error_message = "unknown output format"};
}

}  // namespace svp::builder::batch
