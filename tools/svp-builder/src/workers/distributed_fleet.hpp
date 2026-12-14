#pragma once

// `svp-builder build --distributed` (plan §3.1, §3.5, §7.3, M3, M4): the
// paired workers a build's OCR frame batches and tracking windows may also run
// on.
//
// prepare(), once per build, for every pairing this Mac holds, all at once
// (with `--max-workers N`, at most N at a time in pairing id order, the next
// pairing taking the place of a worker that is not ready, until N are):
//   1. reach the worker by pairing id and send HELLO with this build's
//      runtime, macOS, and thread plan; the worker refuses a different macOS
//      version or a host-dependent thread plan, and is left out;
//   2. make sure it holds this runtime, the bundles the split stages' tasks
//      name (PP-OCR; detector, depth, and embedding for tracking; verified
//      there against the model lock), and the source media as a
//      BLAKE3-verified blob;
//   3. take its OCR and tracking slots from its calibration records,
//      measuring a type first when its record is missing or stale;
// while this Mac's own capacities are taken (or measured) the same way.
// A worker that cannot be reached or used is reported and left out; the
// build goes on with the others, or with this Mac alone. With
// `--require-workers N`, wait for N calibrated participants before starting
// work, and check the final verified count before publishing. Source supply
// runs alongside calibration and the build, except that a worker upgrading
// its service must first close its supply session and restart.
//
// Each ready worker becomes one RemoteExecutor per split stage, restricted to
// that stage's task type (ocr.frame_batch, track.window) and sized by its
// measured slots, whose sessions repeat the HELLO and supply checks (cheap
// once everything is there) before their leases are sent.
//
// When the fleet is destroyed (the build has ended, however it ended), every
// worker it reached is told to release the build's source and the staged
// files its dispatched tasks read (build_blob_release.hpp).

#include "build_blob_release.hpp"
#include "ocr_calibration_runs.hpp"

#include "svp/builder/distributed_execution.hpp"
#include "svp/exec/remote/remote_executor.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

namespace svp::builder::workers {

struct DistributedFleetOptions {
  // --require-workers: the build fails unless at least this many workers
  // are ready.
  std::size_t require_workers = 0;
  // --max-workers: at most this many paired workers are prepared at once and
  // used, in pairing id order, the next replacing one that is not ready
  // (worker_cap.hpp); 0: every one.
  std::size_t max_workers = 0;
  bool quiet = false;
};

class PairedWorkerFleet final : public DistributedExecution {
 public:
  explicit PairedWorkerFleet(DistributedFleetOptions options);
  ~PairedWorkerFleet() override;

  [[nodiscard]] DistributedFleet prepare(const DistributedOcrWork& work) override;

 private:
  DistributedFleetOptions options_;
  std::vector<std::unique_ptr<svp::exec::Executor>> executors_;
  // Shared with the dispatched executors, which add the staged files they
  // send.
  std::shared_ptr<BuildBlobRelease> release_;
};

}  // namespace svp::builder::workers
