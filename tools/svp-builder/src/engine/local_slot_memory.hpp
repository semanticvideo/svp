#pragma once

// The memory record of one build's task slots on this Mac: what every task
// running on them is estimated to need, whichever stage started it, and
// whether one more may start.
//
// Slots are sized before the build runs from each task type's calibrated
// peak (calibration/capacity_sweep.hpp). A task estimated above that peak is
// oversized (a text batch with a text far longer than the calibration texts):
// the sizing never allowed for it. So:
//   * While no oversized task runs here, every other task starts as it always
//     has: it is recorded, and no memory is read.
//   * An oversized task starts only when it fits beside the tasks running
//     here.
//   * While an oversized task runs here, any other task also starts only when
//     it fits beside them. This ends when the oversized task does, however it
//     ends.
//   * With nothing running here a task always starts, whatever its estimate.
//     So a task is only ever declined while another one runs, and none waits
//     forever.
//
// What fits. Free memory already excludes what running tasks hold, but not
// what they will still take, so their estimates are compared with the memory
// that was free when the oversized work began: the running estimates plus the
// new one must stay within it. The memory free now must also cover the new
// task by itself, which accounts for anything else on this Mac that has grown
// since. Tasks already running when the oversized work begins count in full,
// which errs toward declining: a declined task only starts later, while one
// admitted wrongly could exhaust the Mac.
//
// Nothing gives a declined task an earlier turn. An oversized task may start
// after every smaller one its stage has.
//
// Thread-safe. A decision and the reservation it makes are one step, so two
// oversized tasks asking at once are never both admitted against the same
// free memory. Other builds on this Mac are seen only through free memory.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

namespace svp::builder::engine {

class LocalSlotMemory {
 public:
  // Bytes this Mac can give its slots now (DistributedFleet::
  // free_memory_for_slots). Called only to start an oversized task or while
  // one runs, under this record's lock.
  using FreeMemory = std::function<std::uint64_t()>;

  // One running task's place in the record, given back when destroyed.
  class Reservation {
   public:
    Reservation(LocalSlotMemory& memory, std::uint64_t estimated_mb, bool oversized)
        : memory_(&memory), estimated_mb_(estimated_mb), oversized_(oversized) {}
    Reservation(Reservation&& other) noexcept
        : memory_(std::exchange(other.memory_, nullptr)),
          estimated_mb_(other.estimated_mb_),
          oversized_(other.oversized_) {}
    Reservation& operator=(Reservation&&) = delete;
    ~Reservation() {
      if (memory_ != nullptr) memory_->release(estimated_mb_, oversized_);
    }

   private:
    LocalSlotMemory* memory_;
    std::uint64_t estimated_mb_;
    bool oversized_;
  };

  struct Decision {
    // Set when the task may start.
    std::optional<Reservation> reservation;
    // Why it may not; empty when it may.
    std::string decline_reason;
  };

  explicit LocalSlotMemory(FreeMemory free_memory) : free_memory_(std::move(free_memory)) {}
  LocalSlotMemory(const LocalSlotMemory&) = delete;
  LocalSlotMemory& operator=(const LocalSlotMemory&) = delete;

  // `calibrated_mb` is the peak the task's slots were sized for; unset when
  // they were sized for the largest task of the type, so none is oversized.
  // The record must outlive the reservation.
  [[nodiscard]] Decision start(std::uint64_t estimated_mb,
                               std::optional<std::uint64_t> calibrated_mb) {
    const std::lock_guard lock(mutex_);
    const bool oversized = calibrated_mb.has_value() && estimated_mb > *calibrated_mb;
    if (oversized || oversized_running_ > 0) {
      const std::uint64_t free_mb = free_memory_() / kBytesPerMiB;
      const std::uint64_t budget_mb = oversized_running_ > 0 ? oversized_budget_mb_ : free_mb;
      const bool fits = estimated_mb <= free_mb && running_mb_ + estimated_mb <= budget_mb;
      if (running_tasks_ > 0 && !fits) {
        return {.reservation = std::nullopt,
                .decline_reason = "task needs " + std::to_string(estimated_mb) +
                                  " MiB beside running tasks that need up to " +
                                  std::to_string(running_mb_) + " MiB; this Mac has " +
                                  std::to_string(free_mb) + " MiB free for its slots, of " +
                                  std::to_string(budget_mb) + " MiB"};
      }
      oversized_budget_mb_ = budget_mb;
    }
    ++running_tasks_;
    running_mb_ += estimated_mb;
    if (oversized) ++oversized_running_;
    Decision admitted;
    admitted.reservation.emplace(*this, estimated_mb, oversized);
    return admitted;
  }

  // Tasks holding a reservation now.
  [[nodiscard]] std::size_t running_tasks() const {
    const std::lock_guard lock(mutex_);
    return running_tasks_;
  }

 private:
  static constexpr std::uint64_t kBytesPerMiB = 1024 * 1024;

  void release(std::uint64_t estimated_mb, bool oversized) {
    const std::lock_guard lock(mutex_);
    if (oversized) --oversized_running_;
    --running_tasks_;
    running_mb_ -= estimated_mb;
  }

  FreeMemory free_memory_;
  mutable std::mutex mutex_;
  std::size_t running_tasks_ = 0;
  std::uint64_t running_mb_ = 0;
  std::size_t oversized_running_ = 0;
  // The memory that was free when the first of the oversized tasks running
  // now started; meaningful only while one runs.
  std::uint64_t oversized_budget_mb_ = 0;
};

}  // namespace svp::builder::engine
