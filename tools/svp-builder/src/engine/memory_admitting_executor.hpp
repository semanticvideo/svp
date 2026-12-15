#pragma once

// This Mac's in-process slots for one task type, recorded in the build's
// LocalSlotMemory (local_slot_memory.hpp), which decides whether each task
// may start. A task it declines is reported as a rejected lease: not a failed
// attempt and not a loss, so it uses no retry and never quarantines this Mac
// (svp/exec/scheduler.hpp).
//
// The scheduler then offers these slots nothing until one of their tasks
// ends or its rejection backoff passes, so a declined task is asked about at
// most once per finished task or backoff. While an oversized task waits, its
// stage has about one slot fewer here, and with several slots it may run
// after the stage's other tasks. When at least as many oversized tasks wait
// at the front of the queue as the stage has free slots, its ordinary tasks
// wait too, until another stage's task ends; a stage with one slot then does
// nothing here in the meantime. They all still run: a stage's tasks are fixed
// when it starts, and a task is always admitted once nothing else runs here.
//
// A reservation lasts from assign() until the attempt is reported or the
// scheduler gives the lease up (cancel, expiry, stop). An abandoned attempt
// can hold memory a little longer, which a decision that reads free memory
// still sees. `inner` must outlive this object.

#include "engine/local_slot_memory.hpp"

#include "svp/builder/distributed_execution.hpp"
#include "svp/exec/executor.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace svp::builder::engine {

class MemoryAdmittingExecutor final : public svp::exec::Executor, svp::exec::ExecutorEvents {
 public:
  // `calibrated_mb`: LocalSlotMemory::start.
  MemoryAdmittingExecutor(svp::exec::Executor& inner, std::shared_ptr<LocalSlotMemory> memory,
                          std::optional<std::uint64_t> calibrated_mb)
      : inner_(inner), memory_(std::move(memory)), calibrated_mb_(calibrated_mb) {}

  [[nodiscard]] std::string_view id() const override { return inner_.id(); }
  [[nodiscard]] std::size_t slots() const override { return inner_.slots(); }
  [[nodiscard]] svp::exec::LossQuarantine loss_quarantine() const override {
    return inner_.loss_quarantine();
  }
  [[nodiscard]] bool accepts(const svp::exec::TaskSpec& spec) const override {
    return inner_.accepts(spec);
  }
  void start(svp::exec::ExecutorEvents& events) override {
    events_ = &events;
    inner_.start(*this);
  }
  void assign(const svp::exec::TaskSpec& spec, const svp::exec::Lease& lease) override {
    LocalSlotMemory::Decision decision =
        memory_->start(spec.resources.est_peak_rss_mb, calibrated_mb_);
    if (!decision.reservation) {
      events_->attempt_rejected(lease.lease_id, std::string(kInsufficientMemoryDecline),
                                std::move(decision.decline_reason));
      return;
    }
    {
      const std::lock_guard lock(mutex_);
      running_.emplace(lease.lease_id, std::move(*decision.reservation));
    }
    inner_.assign(spec, lease);
  }
  void cancel(std::string_view lease_id) override {
    end(lease_id);
    inner_.cancel(lease_id);
  }
  void lease_expired(std::string_view lease_id) override {
    end(lease_id);
    inner_.lease_expired(lease_id);
  }
  void stop() override {
    inner_.stop();
    const std::lock_guard lock(mutex_);
    running_.clear();
  }

 private:
  void lease_heartbeat(std::string_view lease_id) override { events_->lease_heartbeat(lease_id); }
  // Each end gives the memory back before the scheduler hears of it, so the
  // work it offers next is decided without the ended task.
  void attempt_finished(std::string_view lease_id, svp::exec::AttemptOutput output) override {
    end(lease_id);
    events_->attempt_finished(lease_id, std::move(output));
  }
  void attempt_failed(std::string_view lease_id, svp::exec::AttemptFailureKind kind,
                      std::string message) override {
    end(lease_id);
    events_->attempt_failed(lease_id, kind, std::move(message));
  }
  void attempt_rejected(std::string_view lease_id, std::string code,
                        std::string message) override {
    end(lease_id);
    events_->attempt_rejected(lease_id, std::move(code), std::move(message));
  }

  void end(std::string_view lease_id) {
    const std::lock_guard lock(mutex_);
    if (const auto found = running_.find(lease_id); found != running_.end()) {
      running_.erase(found);
    }
  }

  svp::exec::Executor& inner_;
  std::shared_ptr<LocalSlotMemory> memory_;
  std::optional<std::uint64_t> calibrated_mb_;
  svp::exec::ExecutorEvents* events_ = nullptr;
  std::mutex mutex_;
  std::map<std::string, LocalSlotMemory::Reservation, std::less<>> running_;
};

}  // namespace svp::builder::engine
