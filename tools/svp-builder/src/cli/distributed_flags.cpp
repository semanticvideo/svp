#include "distributed_flags.hpp"

#include "workers/worker_cap.hpp"

#include <iostream>
#include <string>

void add_distributed_flags(CLI::App& command, bool& distributed, std::size_t& require_workers,
                           std::optional<std::size_t>& max_workers) {
  command.add_flag("--distributed", distributed,
                   "Also run this build's work on this Mac's paired workers "
                   "(svp-builder workers pair); unreachable workers are skipped with a warning");
  command.add_option("--require-workers", require_workers,
                     "Require this many calibrated workers before processing and confirmed "
                     "source copies before publication (implies --distributed)");
  // Added after --require-workers: CLI11 runs option callbacks in the order
  // the options were added, whatever their order on the command line, so
  // require_workers already holds its value here. It never sets
  // `distributed`, and SVP_MAX_WORKERS is read later, only by a distributed
  // build (resolve_max_workers), so neither can turn a build distributed or
  // break --help.
  command.add_option_function<std::size_t>(
      "--max-workers",
      [&require_workers, &max_workers](const std::size_t& value) {
        if (const std::optional<std::string> problem =
                svp::builder::workers::worker_cap_problem(require_workers, value)) {
          throw CLI::ValidationError("--max-workers", *problem);
        }
        max_workers = value;
      },
      "With --distributed: supply and use at most this many paired workers at once, in "
      "pairing id order, another taking the place of one that is not ready; the others "
      "get no build session and no copy of the source. Also SVP_MAX_WORKERS. 0 (the "
      "default) uses every paired worker. Without --distributed or --require-workers it "
      "changes nothing. A video another Mac coordinates (--coordinators) uses all of that "
      "Mac's workers");
}

std::optional<std::size_t> resolve_max_workers(bool distributed, std::size_t require_workers,
                                               std::optional<std::size_t> flag,
                                               std::string_view command_name,
                                               const char* environment) {
  if (flag) {
    return *flag;
  }
  if (!distributed && require_workers == 0) {
    return std::size_t{0};
  }
  if (environment == nullptr || environment[0] == '\0') {
    return std::size_t{0};
  }
  const std::optional<std::size_t> parsed = svp::builder::workers::parse_max_workers(environment);
  if (!parsed) {
    std::cerr << "svp-builder " << command_name
              << ": SVP_MAX_WORKERS must be a whole number of workers (0: no cap)\n";
    return std::nullopt;
  }
  if (const std::optional<std::string> problem =
          svp::builder::workers::worker_cap_problem(require_workers, *parsed)) {
    std::cerr << "svp-builder " << command_name << ": SVP_MAX_WORKERS: " << *problem << "\n";
    return std::nullopt;
  }
  return *parsed;
}
