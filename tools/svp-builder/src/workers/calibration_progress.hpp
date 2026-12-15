#pragma once

// A worker can calibrate on generated media as soon as its runtime and
// models are available. A service upgrade must first finish and restart.
// Calibration progress counts capacity checks, independently of source
// verification and eligibility for video leases.

#include "svp/builder/build_progress.hpp"

#include <cstddef>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace svp::builder::workers {

// The worker_calibration stage for up to `workers` workers (indices 0 ..
// workers-1):
//   - begin(w): worker w starts calibration. The
//     first begin() emits stage_started; each begin() and end() emits a
//     stage_progress in "workers": `current` is the workers whose
//     calibration has ended, `total` the workers begun so far (it grows as
//     workers report their models, so the fraction done can drop);
//   - end(w, ready): worker w's calibration has ended, `ready` when it takes
//     part in the build;
//   - no_more_workers(): no worker will begin any more (the build's worker
//     fill has returned). The stage then closes once every worker begun has
//     ended: stage_completed with how many are ready, or stage_failed when
//     none is or the build was cancelled or failed.
//   - abandon(why) fails a stage that is still open.
// Nothing is emitted unless a worker begins. A worker that begins after the
// stage has closed, or is reported twice, is ignored. Events carry counts
// only, never a worker's name or address. Thread-safe: each event is emitted
// under one lock, so they reach `sink` in order. Nothing here passes on what
// the sink or a hook throws.
class WorkerCalibrationProgress {
 public:
  struct Hooks {
    // Whether the build was cancelled or failed; when it was, the stage fails.
    std::function<bool()> cancelled;
  };

  WorkerCalibrationProgress(BuildProgressSink& sink, std::size_t workers, Hooks hooks = {});

  void begin(std::size_t worker);
  void end(std::size_t worker, bool ready);
  void no_more_workers();
  void abandon(const std::string& why);

 private:
  void emit_locked(const ProgressEvent& event);
  void emit_progress_locked();
  void close_if_done_locked();
  void close_locked(const ProgressEvent& last);
  [[nodiscard]] bool open_locked() const { return started_ && !closed_; }

  BuildProgressSink& sink_;
  Hooks hooks_;
  std::mutex mutex_;
  bool started_ = false;
  bool closed_ = false;
  bool no_more_workers_ = false;
  std::vector<bool> begun_;
  std::vector<bool> ended_;
  std::size_t begun_count_ = 0;
  std::size_t ended_count_ = 0;
  std::size_t ready_count_ = 0;
};

// Ends worker `worker`'s calibration in `progress` (as not ready, unless it
// already ended) when it goes out of scope, however the scope is left, so
// the stage closes even when preparing a worker throws. Null `progress`:
// nothing. Never throws.
class CalibrationEndedOnExit {
 public:
  CalibrationEndedOnExit(WorkerCalibrationProgress* progress, std::size_t worker)
      : progress_(progress), worker_(worker) {}
  ~CalibrationEndedOnExit();
  CalibrationEndedOnExit(const CalibrationEndedOnExit&) = delete;
  CalibrationEndedOnExit& operator=(const CalibrationEndedOnExit&) = delete;

 private:
  WorkerCalibrationProgress* progress_;
  std::size_t worker_;
};

}  // namespace svp::builder::workers
