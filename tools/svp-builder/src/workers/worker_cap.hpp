#pragma once

// --max-workers (distributed_flags.hpp): how many of this Mac's paired
// workers a distributed build supplies and uses at once. Each worker it
// supplies is sent the whole source, so when the copies share one network
// link, the time before the first remote task grows with every worker.
//
// The check and the SVP_MAX_WORKERS parser are inline so the command line
// can use them without the worker libraries; the selection
// (prepare_paired_workers) is in worker_cap.cpp.

#include <algorithm>
#include <cstddef>
#include <exception>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::exec::worker {
struct CoordinatorPairingRecord;
}

namespace svp::builder::workers {

// Why --require-workers cannot be met under --max-workers, or nullopt.
// A cap of 0 is no cap.
[[nodiscard]] inline std::optional<std::string> worker_cap_problem(std::size_t require_workers,
                                                                   std::size_t max_workers) {
  if (max_workers > 0 && require_workers > max_workers) {
    return "--require-workers " + std::to_string(require_workers) +
           " asks for more workers than --max-workers " + std::to_string(max_workers) +
           " lets the build use";
  }
  return std::nullopt;
}

// SVP_MAX_WORKERS as a cap: a whole number of decimal digits only (no sign,
// point, or spaces) that fits, else nullopt.
[[nodiscard]] inline std::optional<std::size_t> parse_max_workers(std::string_view text) {
  if (text.empty()) {
    return std::nullopt;
  }
  std::size_t value = 0;
  for (const char digit : text) {
    if (digit < '0' || digit > '9') {
      return std::nullopt;
    }
    const auto add = static_cast<std::size_t>(digit - '0');
    if (value > (std::numeric_limits<std::size_t>::max() - add) / 10) {
      return std::nullopt;
    }
    value = value * 10 + add;
  }
  return value;
}

// How many of `count` candidates fill_workers starts at once, before any
// returns (candidates 0 .. this-1), and how many ready ones it fills up to:
// every one without a cap (0), else at most `max_workers`. The worker_supply
// stage counts the ones started first from the start (supply_progress.hpp).
[[nodiscard]] inline std::size_t workers_started_first(std::size_t count,
                                                       std::size_t max_workers) {
  return max_workers == 0 ? count : std::min(max_workers, count);
}

// Runs `prepare` for candidates 0 .. count-1, in that order, each on its
// own thread; `prepare` says whether that candidate is ready. With
// `max_workers` 0, or not below `count`, every candidate runs at once.
// Otherwise at most `max_workers` run at once: whenever one returns not
// ready the next starts, until `max_workers` have returned ready or none is
// left. A candidate runs at most once, and one that never runs is never
// called. An exception from `prepare` counts as not ready. Returns, once
// every call has returned, the candidates that ran, in order.
[[nodiscard]] std::vector<std::size_t> fill_workers(
    std::size_t count, std::size_t max_workers, const std::function<bool(std::size_t)>& prepare);

// The paired workers a distributed build prepares (PairedWorkerFleet and
// PairedPieceEncoders): `records` (this Mac's pairings in pairing id order,
// load_coordinator_pairings) run through fill_workers under `max_workers`.
// `left_out`, when the cap left any pairing out, is the line for the caller
// to log on its own thread: "--max-workers N: K of M paired worker(s) left
// out".
struct PreparedWorkers {
  // The indices of the records that were prepared, in order.
  std::vector<std::size_t> prepared;
  std::optional<std::string> left_out;
};
[[nodiscard]] PreparedWorkers prepare_paired_workers(
    const std::vector<svp::exec::worker::CoordinatorPairingRecord>& records,
    std::size_t max_workers, const std::function<bool(std::size_t)>& prepare);

// `prepare()`, or, when it throws anything, `failed(why)`: the exception's
// what(), or "unknown error" for one that is not a std::exception. A worker
// whose preparation throws is then reported as not used, never lost.
template <typename Outcome>
[[nodiscard]] Outcome outcome_or_problem(const std::function<Outcome()>& prepare,
                                         const std::function<Outcome(const std::string&)>& failed) {
  try {
    return prepare();
  } catch (const std::exception& error) {
    return failed(error.what());
  } catch (...) {
    return failed("unknown error");
  }
}

}  // namespace svp::builder::workers
