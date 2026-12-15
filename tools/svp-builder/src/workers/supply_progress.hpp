#pragma once

// Progress for the worker-supply phase of a distributed build
// (distributed_fleet.hpp): the worker_supply stage (build_progress.hpp)
// while PairedWorkerFleet::prepare() sends its paired workers the build's
// source, so a `--progress json` reader sees the copies instead of a silent
// gap between the media probe and the first stage after it.

#include "worker_supplies.hpp"

#include "svp/builder/build_progress.hpp"
#include "svp/exec/frame.hpp"
#include "svp/exec/frame_stream.hpp"
#include "svp/exec/worker/transfer_messages.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace svp::builder::workers {

// Forwards every frame to `inner` unchanged and, once a BLOB_PUT chunk of
// one of `counted` has been written, passes its payload size to `on_bytes`.
// The worker receives exactly what `inner` alone would send; only this Mac
// learns how far the copy has come. A chunk `inner` fails to write is not
// counted, and its error reaches the caller; an error from `on_bytes` never
// does. Used by one session's thread.
class BlobBytesCountingWriter final : public svp::exec::FrameWriter {
 public:
  BlobBytesCountingWriter(svp::exec::FrameWriter& inner,
                          std::vector<svp::exec::worker::BlobRef> counted,
                          std::function<void(std::uint64_t)> on_bytes);

  void write(const svp::exec::Frame& frame) override;

 private:
  svp::exec::FrameWriter& inner_;
  std::vector<svp::exec::worker::BlobRef> counted_;
  std::function<void(std::uint64_t)> on_bytes_;
};

// The least time between two stage_progress events while bytes flow.
inline constexpr std::chrono::milliseconds kSupplyProgressInterval{500};

// While bytes flow, a stage_progress event also waits until another
// 1/kSupplyProgressSteps of the total has settled, so a multi-GB copy reports
// at most this many steps and a reader is not flooded on a fast link.
inline constexpr std::uint64_t kSupplyProgressSteps = 100;

// The worker_supply stage for up to `workers` workers (indices 0 ..
// workers-1), each to be sent `bytes_per_worker` (the build's source). The
// first `expected` of them are counted from the start; a later one is
// counted from begin(), the workers the build tries when one of those is not
// ready (--max-workers, worker_cap.hpp). Without `expected`, every worker is
// counted from the start and begin() changes nothing.
//   - start(): stage_started;
//   - stage_progress in "bytes": `current` is the bytes settled across the
//     workers counted, `total` is bytes_per_worker x workers counted. While
//     bytes flow, at most one per kSupplyProgressInterval and only after
//     another 1/kSupplyProgressSteps of the total; also whenever a worker's
//     supply ends, and whenever begin() adds a worker's share to the total
//     (so the fraction done can drop);
//   - once every counted worker's supply has ended: stage_completed with how
//     many were supplied, or stage_failed when none was or the build was
//     cancelled. With `expected` below `workers`, a replacement may still
//     begin, so the stage also waits until `expected` were supplied or
//     no_more_workers() says none will begin. abandon() fails a stage that
//     is still open.
// A worker's share counts as settled once its supply ends, whether it was
// sent, already held, or failed, so `current` never decreases, never passes
// `total`, and ends at `total`. A worker that is never counted (a pairing
// --max-workers never started, or one begun after the stage closed, as when
// a supplied worker later turns out not to be ready) is never reported:
// what is said about it is ignored. Nothing at all is emitted for no
// workers. Events carry counts only, never a worker's name or address.
// Thread-safe: each event is emitted under one lock, so they reach `sink` in
// order. Nothing here passes on what the sink or a hook throws.
class WorkerSupplyProgress {
 public:
  using Clock = std::chrono::steady_clock;

  struct Hooks {
    // Whether the build was cancelled or failed; when it was, the stage fails.
    std::function<bool()> cancelled;
    // Clock::now when unset.
    std::function<Clock::time_point()> now;
  };

  // Every one of `workers` counted from the start.
  WorkerSupplyProgress(BuildProgressSink& sink, std::uint64_t bytes_per_worker,
                       std::size_t workers, Hooks hooks = {});
  // Workers 0 .. expected-1 counted from the start (at most `workers`), the
  // rest from begin(). `hooks` has no default, so (sink, bytes, workers, {})
  // can only mean the constructor above, never `expected` 0.
  WorkerSupplyProgress(BuildProgressSink& sink, std::uint64_t bytes_per_worker,
                       std::size_t workers, std::size_t expected, Hooks hooks);

  void start();
  // Worker `worker` has started: counted from now, with its share added to
  // the total, while the stage is open. Nothing for a worker already
  // counted, one out of range, or once the stage has closed.
  void begin(std::size_t worker);
  // `bytes` more of worker `worker`'s copy have been written.
  void sent(std::size_t worker, std::uint64_t bytes);
  // Worker `worker`'s supply has ended; `supplied` when it holds everything
  // it was sent. Later reports for it are ignored.
  void supply_ended(std::size_t worker, bool supplied);
  // No worker will begin any more: a stage waiting only for a replacement
  // closes now. Nothing without `expected` below `workers`, or once the
  // stage has closed.
  void no_more_workers();
  // Fails the stage, naming `why`, unless it has closed; every later report
  // is ignored.
  void abandon(const std::string& why);

 private:
  void emit_locked(const ProgressEvent& event);
  // A stage_progress for `current_` and `total_`, unless they were the last
  // one emitted or, when `throttled`, it comes too soon or too little after
  // that one.
  void emit_progress_locked(bool throttled);
  // Completes or fails the stage once nothing more can be reported to it.
  void close_if_done_locked();
  void close_locked(const ProgressEvent& last);
  [[nodiscard]] bool open_locked() const { return started_ && !closed_; }
  // Whether reports for `worker` count: in range, counted, and not ended.
  [[nodiscard]] bool counting_locked(std::size_t worker) const {
    return worker < settled_.size() && begun_[worker] && !ended_[worker];
  }

  BuildProgressSink& sink_;
  std::uint64_t bytes_per_worker_;
  std::uint64_t total_;
  Hooks hooks_;
  std::mutex mutex_;
  bool started_ = false;
  bool closed_ = false;
  std::vector<std::uint64_t> settled_;
  std::vector<bool> begun_;
  std::vector<bool> ended_;
  // The workers counted from the start; below settled_.size() a replacement
  // may begin until no_more_workers().
  std::size_t expected_;
  bool no_more_workers_ = false;
  std::uint64_t current_ = 0;
  std::size_t begun_count_ = 0;
  std::size_t ended_count_ = 0;
  std::size_t supplied_count_ = 0;
  bool emitted_progress_ = false;
  std::uint64_t last_emitted_ = 0;
  std::uint64_t last_emitted_total_ = 0;
  Clock::time_point last_emitted_at_{};
};

// Ends worker `worker`'s supply in `progress` (as not supplied, unless it
// already ended) when it goes out of scope, however the scope is left, so
// the stage closes even when preparing a worker throws. Null `progress`:
// nothing. Never throws.
class SupplyEndedOnExit {
 public:
  SupplyEndedOnExit(WorkerSupplyProgress* progress, std::size_t worker)
      : progress_(progress), worker_(worker) {}
  ~SupplyEndedOnExit();
  SupplyEndedOnExit(const SupplyEndedOnExit&) = delete;
  SupplyEndedOnExit& operator=(const SupplyEndedOnExit&) = delete;

 private:
  WorkerSupplyProgress* progress_;
  std::size_t worker_;
};

// A supply session (supply_worker_session).
using SupplySession = std::function<SuppliedSession(
    svp::exec::FrameReader&, svp::exec::FrameWriter&, const WorkerSupplies&)>;

// `supply` on one worker's session, its copy reported as worker `worker` of
// `progress` when that is set: the supplies' blobs are counted on their way
// out (BlobBytesCountingWriter around `writer`), and the worker's supply
// ends in `progress` however `supply` ends (supplied only when it returns).
// Returns what `supply` returns and rethrows what it throws.
SuppliedSession supply_reporting_progress(const SupplySession& supply,
                                          svp::exec::FrameReader& reader,
                                          svp::exec::FrameWriter& writer,
                                          const WorkerSupplies& supplies,
                                          WorkerSupplyProgress* progress, std::size_t worker);

}  // namespace svp::builder::workers
