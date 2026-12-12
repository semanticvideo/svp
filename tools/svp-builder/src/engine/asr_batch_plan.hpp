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

// Complete-measurement policy: return no estimates (keep the original
// partition) if any eligible Mac lacks a valid sample. The scheduler could
// assign a split to that Mac even if we left it out of the estimate.
[[nodiscard]] std::vector<AsrExecutorTiming> asr_executor_timings(
    const DispatchedTypeCapacity& local, std::span<const DispatchedWorkerCapacity> workers);

using AsrBatches = std::vector<std::vector<svp::vision::tasks::ItemBatch>>;

// Refine the existing time- and byte-bounded batches, in input order, only
// when the estimated time to finish improves. Executors are in dispatch order.
[[nodiscard]] AsrBatches choose_asr_batches(AsrBatches batches,
                                           std::span<const AsrExecutorTiming> executors);

}  // namespace svp::builder::engine
