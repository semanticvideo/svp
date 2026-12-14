#pragma once

// The build settings each build command hands on: parsed CLI options turned
// into the pipeline options, interlace options, batch options and remote
// video.build parameters the commands run with. Runtime objects (progress
// sinks, participation, distributed execution) are added by the commands.

#include "cli_context.hpp"

#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/interlace.hpp"
#include "svp/builder/interlace_batch.hpp"
#include "svp/builder/video_build_parameters.hpp"

#include <filesystem>
#include <string>

// build, .svp output.
[[nodiscard]] svp::builder::BuildPipelineOptions build_pipeline_options(
    const BuildCliOptions& options, const std::string& capture_source_path,
    svp::builder::BuildStage stop_after);

// build, SVPI and embedded SVPI outputs.
[[nodiscard]] svp::builder::InterlaceCreateOptions build_interlace_options(
    const BuildCliOptions& options, const std::string& capture_source_path,
    const std::filesystem::path& output_path);

// build --coordinators: the build settings of the video.build another Mac runs.
void apply_build_parameters(const BuildCliOptions& options,
                            svp::builder::batch::VideoBuildParameters& parameters);

// build-batch: the build settings of every video.build.
void apply_build_batch_parameters(const BuildBatchCliOptions& options,
                                  svp::builder::batch::VideoBuildParameters& parameters);

// interlace create, building source_path (the resized media when
// --max-resolution resized it) with its probe JSON.
[[nodiscard]] svp::builder::InterlaceCreateOptions interlace_create_options(
    const InterlaceCliOptions& opts, const std::string& source_path,
    const std::string& probe_json_path);

// interlace create-batch.
[[nodiscard]] svp::builder::BatchCreateOptions interlace_create_batch_options(
    const InterlaceCliOptions& opts, svp::builder::BatchOutputFormat output_format,
    svp::builder::SidecarVisibility visibility);

// interlace create-batch --coordinators: the build settings of the
// video.build another Mac runs.
void apply_create_batch_parameters(const InterlaceCliOptions& opts,
                                   svp::builder::BatchOutputFormat output_format,
                                   svp::builder::batch::VideoBuildParameters& parameters);
