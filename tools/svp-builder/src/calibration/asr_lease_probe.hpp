#pragma once

#include "svp/builder/asr_batch_costs.hpp"
#include "svp/exec/attempt_event.hpp"
#include "svp/exec/result_commit_sink.hpp"

#include <chrono>
#include <optional>
#include <string>

namespace svp::builder::calibration {

// The single-slot step has two consecutive leases with no queue contention:
// its initial warm-up and the first timed batch. Later steps share the session
// and may run concurrently, so they cannot give another clean startup sample.
class AsrLeaseProbe {
 public:
  using Clock = std::chrono::steady_clock;

  void observe(const svp::exec::AttemptEvent& event,
               const svp::exec::InMemoryResultCommitSink& sink,
               Clock::time_point now = Clock::now());
  [[nodiscard]] std::optional<AsrBatchCosts> costs(std::uint64_t repeat_items,
                                                  std::uint64_t clip_bytes) const;

 private:
  std::string lease_;
  Clock::time_point started_;
  std::optional<double> first_;
  std::optional<double> repeat_;
  bool invalid_ = false;
};

}  // namespace svp::builder::calibration
