#include "distributed_cli.hpp"

#if defined(__APPLE__)
#include "workers/distributed_fleet.hpp"
#include "workers/paired_piece_encoders.hpp"
#endif

#include <iostream>
#include <string>

std::optional<std::shared_ptr<svp::builder::DistributedExecution>>
make_cli_distributed_execution(bool distributed, std::size_t require_workers,
                               std::size_t max_workers, bool quiet,
                               std::string_view command_name) {
  if (!distributed && require_workers == 0) {
    return std::shared_ptr<svp::builder::DistributedExecution>{};
  }
#if defined(__APPLE__)
  return std::shared_ptr<svp::builder::DistributedExecution>(
      std::make_shared<svp::builder::workers::PairedWorkerFleet>(
          svp::builder::workers::DistributedFleetOptions{.require_workers = require_workers,
                                                         .max_workers = max_workers,
                                                         .quiet = quiet}));
#else
  (void)max_workers;
  (void)quiet;
  std::cerr << "svp-builder " << command_name << ": --distributed needs macOS (paired workers)\n";
  return std::nullopt;
#endif
}

std::shared_ptr<svp::builder::resize::RemotePieceEncoders> make_cli_remote_piece_encoders(
    bool distributed, std::size_t require_workers, std::size_t max_workers,
    const std::filesystem::path& ffmpeg_path) {
  if (!distributed && require_workers == 0) {
    return nullptr;
  }
#if defined(__APPLE__)
  return std::make_shared<svp::builder::workers::PairedPieceEncoders>(ffmpeg_path, max_workers);
#else
  (void)max_workers;
  (void)ffmpeg_path;
  return nullptr;
#endif
}
