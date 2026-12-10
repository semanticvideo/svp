#include "worker_cap.hpp"

#include "svp/exec/cancellation_token.hpp"
#include "svp/exec/worker/pairing_store.hpp"

#include <algorithm>
#include <condition_variable>
#include <future>
#include <mutex>

namespace svp::builder::workers {

std::vector<std::size_t> fill_workers(std::size_t count, std::size_t max_workers,
                                      const std::function<bool(std::size_t)>& prepare,
                                      const std::function<void(std::size_t)>& not_started) {
  const std::size_t wanted = workers_started_first(count, max_workers);
  std::mutex mutex;
  std::condition_variable returned;
  std::size_t running = 0;
  std::size_t ready = 0;
  std::size_t next = 0;
  std::vector<std::size_t> ran;
  // Declared after what the calls touch: if starting one throws, these
  // futures wait for the calls already running before anything goes away.
  std::vector<std::future<void>> calls;
  // Reserved up front: growing either below must not throw while a call
  // is running and the lock is held.
  ran.reserve(count);
  calls.reserve(count);
  std::unique_lock<std::mutex> lock(mutex);
  while (true) {
    while (next < count && ready + running < wanted) {
      const std::size_t candidate = next++;
      try {
        calls.push_back(std::async(std::launch::async, [&, candidate] {
          bool is_ready = false;
          try {
            is_ready = prepare(candidate);
          } catch (...) {
          }
          {
            const std::lock_guard<std::mutex> done(mutex);
            --running;
            if (is_ready) {
              ++ready;
            }
          }
          returned.notify_all();
        }));
      } catch (...) {
        lock.unlock();
        if (not_started) {
          for (std::size_t never = candidate; never < count; ++never) {
            try {
              not_started(never);
            } catch (...) {
            }
          }
        }
        throw;
      }
      ++running;
      ran.push_back(candidate);
    }
    if (running == 0) {
      break;
    }
    returned.wait(lock);
  }
  lock.unlock();
  for (std::future<void>& call : calls) {
    call.get();
  }
  return ran;
}

PreparedWorkers prepare_paired_workers(
    const std::vector<svp::exec::worker::CoordinatorPairingRecord>& records,
    std::size_t max_workers, const std::function<bool(std::size_t)>& prepare,
    const std::function<void(std::size_t)>& not_started,
    const svp::exec::CancellationToken* cancellation) {
  PreparedWorkers result{.prepared = fill_workers(records.size(), max_workers, prepare, not_started),
                         .left_out = std::nullopt,
                         .cancelled = cancellation && cancellation->requested()};
  if (!result.cancelled && max_workers > 0 && result.prepared.size() < records.size()) {
    result.left_out = "--max-workers " + std::to_string(max_workers) + ": " +
                      std::to_string(records.size() - result.prepared.size()) + " of " +
                      std::to_string(records.size()) + " paired worker(s) left out";
  }
  return result;
}

}  // namespace svp::builder::workers
