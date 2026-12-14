#pragma once

#include "svp/builder/distributed_execution.hpp"
#include "svp/vision/tasks/item_batch_policy.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace svp::builder::engine {

struct AsrExecutorTiming {
  std::size_t slots = 0;
  double chunk_seconds = 0.0;
  double batch_overhead_seconds = 0.0;
  double startup_seconds = 0.0;
};

// Use the original partition unless the provider reports measured worker
// capacities and every eligible Mac has usable timings. The scheduler could
// assign a split to any eligible Mac.
[[nodiscard]] std::vector<AsrExecutorTiming> asr_executor_timings(
    const DispatchedTypeCapacity& local, std::span<const DispatchedWorkerCapacity> workers,
    double audio_bytes);

using AsrBatches = std::vector<std::vector<svp::vision::tasks::ItemBatch>>;

// Refine the existing time- and byte-bounded batches, in input order, only
// when the estimated time to finish improves. Executors are in dispatch order.
[[nodiscard]] AsrBatches choose_asr_batches(AsrBatches batches,
                                           std::span<const AsrExecutorTiming> executors);

}  // namespace svp::builder::engine
