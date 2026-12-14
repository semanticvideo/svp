#include "engine/asr_batch_plan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <queue>
#include <utility>

namespace svp::builder::engine {
namespace {

using svp::vision::tasks::ItemBatch;

struct Slot {
  const AsrExecutorTiming* timing;
  std::size_t order;
  double free_at = 0.0;
  bool started = false;
};

struct Later {
  bool operator()(const Slot& left, const Slot& right) const {
    if (left.free_at != right.free_at) {
      return left.free_at > right.free_at;
    }
    return left.order > right.order;
  }
};

std::vector<Slot> slots_in_dispatch_order(std::span<const AsrExecutorTiming> executors) {
  std::vector<Slot> slots;
  // The scheduler gives each Mac one batch before filling second slots.
  for (std::size_t depth = 0;; ++depth) {
    const std::size_t before = slots.size();
    for (const AsrExecutorTiming& executor : executors) {
      if (depth < executor.slots) {
        slots.push_back({.timing = &executor, .order = slots.size()});
      }
    }
    if (slots.size() == before) {
      return slots;
    }
  }
}

std::vector<std::uint64_t> batch_sizes(const AsrBatches& batches) {
  std::vector<std::uint64_t> sizes;
  for (const auto& work : batches) {
    for (const ItemBatch& batch : work) {
      sizes.push_back(batch.count);
    }
  }
  // Independent tasks with a longer estimate are offered first.
  std::sort(sizes.begin(), sizes.end(), std::greater<>());
  return sizes;
}

double finish_estimate(const std::vector<Slot>& slots, const std::vector<std::uint64_t>& sizes) {
  std::priority_queue<Slot, std::vector<Slot>, Later> available(Later{}, slots);
  double finish = 0.0;
  for (const std::uint64_t size : sizes) {
    Slot slot = available.top();
    available.pop();
    const AsrExecutorTiming& timing = *slot.timing;
    // Charge startup on the first lease on a slot. This is conservative on
    // a Mac where several slots share a worker session and cached models.
    slot.free_at += (slot.started ? 0.0 : timing.startup_seconds) +
                    timing.batch_overhead_seconds + size * timing.chunk_seconds;
    slot.started = true;
    finish = std::max(finish, slot.free_at);
    available.push(slot);
  }
  return finish;
}

AsrBatches split_batches(const AsrBatches& batches, std::uint64_t max_items) {
  AsrBatches result(batches.size());
  for (std::size_t work = 0; work < batches.size(); ++work) {
    for (const ItemBatch& batch : batches[work]) {
      for (std::uint64_t offset = 0; offset < batch.count;) {
        const std::uint64_t count = std::min(max_items, batch.count - offset);
        result[work].push_back({.first = batch.first + offset, .count = count});
        offset += count;
      }
    }
  }
  return result;
}

}  // namespace

std::vector<AsrExecutorTiming> asr_executor_timings(
    const DispatchedTypeCapacity& local, std::span<const DispatchedWorkerCapacity> workers,
    double audio_bytes) {
  if (workers.empty()) return {};
  std::vector<AsrExecutorTiming> timings;
  const auto add = [&](std::size_t slots, const auto& capacity, bool remote) {
    if (slots == 0) {
      return true;
    }
    const auto& costs = capacity.asr_costs;
    if (!costs || !std::isfinite(costs->first_seconds) || costs->first_seconds < 0.0 ||
        !std::isfinite(costs->repeat_seconds) || costs->repeat_seconds < 0.0 ||
        costs->repeat_items == 0 || costs->clip_bytes == 0) {
      return false;
    }
    // The sweep times a whole warm batch. Remove its amortized overhead
    // here only, so we pay it once per proposed batch, not twice. Leave
    // the original rate alone for baseline sizing and task specifications.
    const double chunk = capacity.seconds_per_item - costs->repeat_seconds / costs->repeat_items;
    if (!std::isfinite(chunk) || chunk <= 0.0) {
      return false;
    }
    // Workers are supplied every distinct WAV once per session. The first
    // lease's extra time mixes fixed startup and transfer, so scale the full
    // difference when production audio is larger than the calibration clip.
    const double startup = remote ? std::max(0.0, costs->first_seconds - costs->repeat_seconds) *
                                       std::max(1.0, audio_bytes / costs->clip_bytes)
                                  : 0.0;
    if (!std::isfinite(startup)) return false;
    timings.push_back({.slots = slots, .chunk_seconds = chunk,
                       .batch_overhead_seconds = costs->repeat_seconds,
                       .startup_seconds = startup});
    return true;
  };
  if (!add(local.coordinator_slots, local, false)) {
    return {};
  }
  for (const auto& worker : workers) {
    if (!add(worker.slots, worker, true)) {
      return {};
    }
  }
  return timings;
}

AsrBatches choose_asr_batches(AsrBatches batches, std::span<const AsrExecutorTiming> executors) {
  const auto slots = slots_in_dispatch_order(executors);
  const auto original_sizes = batch_sizes(batches);
  if (slots.size() < 2 || original_sizes.empty()) {
    return batches;
  }
  double best_finish = finish_estimate(slots, original_sizes);
  AsrBatches best;
  // A split can only shrink the original time and byte limits. Try the
  // coarsest sizes first so equal estimates keep the cheaper task count.
  for (std::uint64_t cap = original_sizes.front(); cap > 1;) {
    AsrBatches candidate = split_batches(batches, --cap);
    const double finish = finish_estimate(slots, batch_sizes(candidate));
    if (finish < best_finish) {
      best_finish = finish;
      best = std::move(candidate);
    }
  }
  return best.empty() ? std::move(batches) : std::move(best);
}

}  // namespace svp::builder::engine
