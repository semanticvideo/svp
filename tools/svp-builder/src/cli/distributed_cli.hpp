#pragma once

// --distributed / --require-workers / --max-workers for every command that
// builds a package (build, build-batch, interlace create, interlace
// create-batch): the same flags and the same paired-worker fleet, so every
// build path can use this Mac's workers.

#include "distributed_flags.hpp"
#include "resize/split_resize.hpp"
#include "svp/builder/distributed_execution.hpp"

#include <CLI/CLI.hpp>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>

// The build's paired workers when --distributed or --require-workers was
// given, null otherwise; at most `max_workers` of them are supplied and used
// (0: every one). nullopt (after printing why) when this platform has no
// paired workers; the command then exits 2.
[[nodiscard]] std::optional<std::shared_ptr<svp::builder::DistributedExecution>>
make_cli_distributed_execution(bool distributed, std::size_t require_workers,
                               std::size_t max_workers, bool quiet,
                               std::string_view command_name);

// The paired workers that encode --max-resolution's pieces with this Mac
// (resize/split_resize.hpp) when --distributed or --require-workers was
// given, null otherwise or on a platform without paired workers (where
// make_cli_distributed_execution reports it). At most `max_workers` Macs
// encode at once (0: every one). `ffmpeg_path`: the build's.
[[nodiscard]] std::shared_ptr<svp::builder::resize::RemotePieceEncoders>
make_cli_remote_piece_encoders(bool distributed, std::size_t require_workers,
                               std::size_t max_workers,
                               const std::filesystem::path& ffmpeg_path);
