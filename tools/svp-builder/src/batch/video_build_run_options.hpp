#pragma once

// The options one video.build run hands its build (video_build_run.hpp): the
// interlace create options of an SVPI or embedded SVPI output, and the build
// pipeline options of an .svp output, from the run's parameters and this
// Mac's paths and tools.

#include "video_build_run.hpp"

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/interlace.hpp"

#include <filesystem>

namespace svp::builder::batch {

[[nodiscard]] InterlaceCreateOptions video_build_interlace_options(
    const VideoBuildRunOptions& options, const std::filesystem::path& output_path);

[[nodiscard]] BuildPipelineOptions video_build_pipeline_options(const VideoBuildRunOptions& options);

}  // namespace svp::builder::batch
