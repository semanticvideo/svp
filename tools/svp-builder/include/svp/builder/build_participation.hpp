#pragma once

// Which Macs took part in one build and what each did, for the run report's
// `workers` list (build_run_report.hpp). One entry is this Mac; the others
// are the paired workers a --distributed build considered, in the order it
// considered them.
//
// The worker fleet (workers/distributed_fleet.hpp) reports each worker it
// considered: where it reached it, what it sent it, and how its preparation
// ended. The scheduler runs report every attempt (svp/exec/attempt_event.hpp)
// with its task type; an executor the fleet assigned to a worker counts for
// that worker, and every other executor runs in this process, so it counts
// for this Mac.
//
// Nothing here depends on --quiet or on the progress output. Thread-safe.

#include "svp/exec/attempt_event.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder {

// How a Mac took part in the build.
enum class MacOutcome {
  // Ready for the build's tasks (this Mac always is).
  used,
  // Prepared but not ready: unreachable, refused, or not calibrated.
  not_ready,
  // Cut off: it stopped moving while being supplied, or the scheduler
  // stopped giving it work after it was lost or failed repeatedly.
  cut_off,
  // Never prepared: --max-workers was reached first.
  over_cap,
};

[[nodiscard]] std::string_view mac_outcome_name(MacOutcome outcome) noexcept;

// What this Mac sent one worker for the build.
struct WorkerTransfer {
  // Bytes this Mac sent it directly: runtime, model bundles, and blobs.
  std::uint64_t bytes_received = 0;
  // Bytes it received from another worker through the source relay.
  std::uint64_t bytes_relayed = 0;
  bool runtime_pushed = false;
  std::vector<std::string> model_bundles_pushed;
};

struct MacParticipation {
  bool this_mac = false;
  // Empty for this Mac.
  std::string pairing_id;
  // Where this Mac reached the worker; empty for this Mac and for a worker
  // never reached.
  std::string address;
  MacOutcome outcome = MacOutcome::used;
  std::string outcome_detail;
  std::uint64_t tasks_committed = 0;
  std::map<std::string, std::uint64_t, std::less<>> tasks_by_type;
  // Attempts that failed, expired, or ran past their deadline.
  std::uint64_t failed_attempts = 0;
  // Leases its admission turned away.
  std::uint64_t declined_leases = 0;
  // Each lease from leased to its end, summed.
  std::int64_t busy_ms = 0;
  WorkerTransfer transfer;
};

class BuildParticipation {
 public:
  // Milliseconds on a steady clock; the default is std::chrono::steady_clock.
  using NowMs = std::function<std::int64_t()>;

  explicit BuildParticipation(NowMs now_ms = {});

  // The fleet considered this worker; a worker reported first by any call
  // below is considered by that call. A worker considered and never given
  // an outcome is reported as not ready.
  void consider_worker(std::string_view pairing_id);
  void worker_reached(std::string_view pairing_id, std::string address);
  // Adds one supplied session's transfer (the preparation's, then each
  // session's of the executors that run its tasks).
  void worker_supplied(std::string_view pairing_id, const WorkerTransfer& transfer);
  void worker_outcome(std::string_view pairing_id, MacOutcome outcome, std::string detail);
  // Attempts on `executor_id` count for this worker.
  void worker_executor(std::string_view executor_id, std::string_view pairing_id);

  // Lease IDs and executor quarantine are local to a scheduler run.
  using SchedulerId = std::uint64_t;
  [[nodiscard]] SchedulerId new_scheduler();
  void scheduler_executor(SchedulerId scheduler, std::string_view executor_id);
  void observe(SchedulerId scheduler, const svp::exec::AttemptEvent& event,
               std::string_view task_type);

  // This Mac first, then the workers in the order they were considered.
  // Outstanding leases count through the snapshot time.
  [[nodiscard]] std::vector<MacParticipation> macs() const;

 private:
  MacParticipation& worker_locked(std::string_view pairing_id);
  using ScopedId = std::pair<SchedulerId, std::string>;

  struct OpenLease {
    std::string executor_id;
    std::int64_t leased_at_ms = 0;
  };

  NowMs now_ms_;
  mutable std::mutex mutex_;
  MacParticipation this_mac_;
  std::vector<MacParticipation> workers_;
  std::map<std::string, std::string, std::less<>> executor_pairing_;
  SchedulerId next_scheduler_ = 0;
  // Under each pairing, the executors actually handed to schedulers and
  // their quarantine reasons, if any.
  std::map<std::string, std::map<ScopedId, std::optional<std::string>>, std::less<>>
      scheduler_executors_;
  std::map<ScopedId, OpenLease> open_leases_;
};

}  // namespace svp::builder
