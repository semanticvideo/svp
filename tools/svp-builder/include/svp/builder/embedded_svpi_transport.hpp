#pragma once

#include "svp/builder/build_progress.hpp"
#include "svp/builder/interlace.hpp"
#include "svp/validation/report.hpp"

#include <filesystem>
#include <memory>
#include <string>

namespace svp::builder {

// Builds the SVPI and embeds it in a copy of the source container. The build
// holds its recovery journal next to output_path (`<output>-journal/`, with
// its build lock) from its start until the output is written, so no other
// build of the output starts meanwhile; svpi_options.journal_mode is --resume
// / --fresh. The SVPI it embeds is built, with its own journal, in
// `<output>-embedding/`, so an interrupted build resumes without rerunning
// finished stages; when only the embedding was left, --resume embeds again
// and replaces any output the interrupted embedding wrote. Otherwise an
// existing output needs overwrite_output. A cancel stops the build before the
// embedding at the latest. The journal and the working folder are removed
// once the output is written and validated, and kept otherwise.
struct EmbeddedTransportBuildOptions {
  InterlaceCreateOptions svpi_options;
  std::filesystem::path output_path;
  bool overwrite_output = false;
};

struct EmbeddedTransportBuildResult {
  bool success = false;
  std::filesystem::path output_path;
  // The embedding's own findings.
  svp::validation::ValidationReport validation_report;
  // Complete: the errors a refused SVPI or a refused embedding failed for are
  // listed in it, so callers add nothing.
  std::string error_message;
  // Why the SVPI's package build did not complete, when it did not.
  BuildPipelineFailure pipeline_failure = BuildPipelineFailure::none;
  // Process exit status that failure calls for (0 when none does).
  int pipeline_exit_code = 0;
};

[[nodiscard]] EmbeddedTransportBuildResult build_embedded_svpi_transport(
    const EmbeddedTransportBuildOptions& options);

struct EmbeddedTransportEmbedOptions {
  std::filesystem::path container_path;
  std::filesystem::path svpi_path;
  std::filesystem::path output_path;
  std::filesystem::path validation_codes_path;
  std::string ffprobe_path = "ffprobe";
  bool replace_existing = false;
  bool overwrite_output = false;
  std::shared_ptr<BuildProgressSink> progress_sink;
};

struct EmbeddedTransportEmbedResult {
  bool success = false;
  std::filesystem::path output_path;
  svp::validation::ValidationReport validation_report;
  std::string error_message;
};

[[nodiscard]] EmbeddedTransportEmbedResult embed_svpi_transport(
    const EmbeddedTransportEmbedOptions& options);

struct EmbeddedTransportExtractOptions {
  std::filesystem::path container_path;
  std::filesystem::path output_path;
  std::filesystem::path validation_codes_path;
  bool overwrite_output = false;
};

struct EmbeddedTransportExtractResult {
  bool success = false;
  bool package_valid = false;
  std::filesystem::path output_path;
  svp::validation::ValidationReport validation_report;
  std::string error_message;
};

[[nodiscard]] EmbeddedTransportExtractResult extract_svpi_transport(
    const EmbeddedTransportExtractOptions& options);

struct EmbeddedTransportStripOptions {
  std::filesystem::path container_path;
  std::filesystem::path output_path;
  bool overwrite_output = false;
};

struct EmbeddedTransportStripResult {
  bool success = false;
  std::filesystem::path output_path;
  std::string error_message;
};

[[nodiscard]] EmbeddedTransportStripResult strip_svpi_transport(
    const EmbeddedTransportStripOptions& options);

}  // namespace svp::builder
