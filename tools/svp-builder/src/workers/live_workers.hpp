#pragma once

#include "svp/audio/tasks/asr_chunk_batch.hpp"
#include "svp/audio/tasks/diarize_window.hpp"
#include "svp/builder/distributed_execution.hpp"
#include "svp/vision/tasks/embed_text_batch_parameters.hpp"

#include <condition_variable>
#include <mutex>

namespace svp::builder::workers {

// Only these tasks carry their complete input separately (staged WAV or
// inline text). Unknown task types must wait for the verified source.
inline bool needs_video(std::string_view type) {
  return type != svp::audio::tasks::kAsrChunkBatchTaskType &&
         type != svp::audio::tasks::kDiarizeWindowTaskType &&
         type != svp::vision::tasks::kEmbedTextBatchTaskType;
}

using Capacities = std::map<std::string, DispatchedWorkerCapacity, std::less<>>;

// One entry per pairing, in the existing cap/replacement order. Calibration
// and source confirmation can arrive in either order. Neither alone admits
// a video lease. A failed candidate stops advertising before its replacement
// can be started by the cap policy.
class LiveWorkers {
 public:
  explicit LiveWorkers(std::size_t count, bool capped = false)
      : workers_(count), capped_(capped) {}

  void calibrated(std::size_t index, Capacities capacities) {
    const std::lock_guard lock(mutex_);
    workers_.at(index).capacities = std::move(capacities);
    changed_.notify_all();
  }

  void verified(std::size_t index) {
    const std::lock_guard lock(mutex_);
    workers_.at(index).verified = true;
    changed_.notify_all();
  }

  void failed(std::size_t index) {
    const std::lock_guard lock(mutex_);
    workers_.at(index) = {};
    changed_.notify_all();
  }

  [[nodiscard]] std::optional<DispatchedWorkerCapacity> capacity(
      std::size_t index, std::string_view type) const {
    const std::lock_guard lock(mutex_);
    const Worker& worker = workers_.at(index);
    if (!eligible(worker, type)) return std::nullopt;
    const auto found = worker.capacities.find(type);
    if (found == worker.capacities.end() || !found->second.slots) return std::nullopt;
    return found->second;
  }

  [[nodiscard]] bool may_offer(std::string_view type) const {
    const std::lock_guard lock(mutex_);
    if (!finished_) return !workers_.empty();
    for (const auto& worker : workers_) {
      const auto found = worker.capacities.find(type);
      if (eligible(worker, type) && found != worker.capacities.end() && found->second.slots) {
        return true;
      }
    }
    return false;
  }

  void finish() {
    const std::lock_guard lock(mutex_);
    finished_ = true;
    changed_.notify_all();
  }

  // --require-workers checks usable workers before starting the graph.
  // The owner checks the final verified count again before publication.
  bool wait_for_minimum(std::size_t minimum) {
    if (!minimum) return true;
    std::unique_lock lock(mutex_);
    const auto enough = [&] {
      std::size_t count = 0;
      for (const Worker& worker : workers_) {
        for (const auto& [type, capacity] : worker.capacities) {
          if (capacity.slots && eligible(worker, type)) {
            if (++count >= minimum) return true;
            break;
          }
        }
      }
      return false;
    };
    changed_.wait(lock, [&] { return finished_ || enough(); });
    return enough();
  }

 private:
  struct Worker {
    Capacities capacities;
    bool verified = false;
  };
  // A capped candidate that fails supply can be immediately replaced. Wait
  // for its verified copy before leasing any tasks so a replacement never
  // inherits a slot that still has outstanding work on the previous Mac.
  bool eligible(const Worker& worker, std::string_view type) const {
    return worker.verified || (!capped_ && !needs_video(type));
  }
  std::vector<Worker> workers_;
  const bool capped_;
  mutable std::mutex mutex_;
  std::condition_variable changed_;
  bool finished_ = false;
};

}  // namespace svp::builder::workers
