#include "engine/asr_batch_plan.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <vector>

namespace {
using svp::builder::engine::AsrBatches;
using svp::builder::engine::AsrExecutorTiming;
using svp::builder::engine::choose_asr_batches;

void require(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
  }
}

void idle_slots_reduce_the_longest_batch() {
  const AsrBatches input{{{0, 9}}};
  const std::array executors{
      AsrExecutorTiming{.slots = 1, .chunk_seconds = 2.0},
      AsrExecutorTiming{.slots = 2, .chunk_seconds = 2.0},
      AsrExecutorTiming{.slots = 0, .chunk_seconds = 0.1},
  };
  require(choose_asr_batches(input, executors) == AsrBatches{{{0, 3}, {3, 3}, {6, 3}}},
          "the three eligible slots should get equal work with the fewest batches");
}

void startup_can_make_leaving_a_worker_idle_faster() {
  const AsrBatches input{{{0, 5}}};
  const std::array executors{
      AsrExecutorTiming{.slots = 1, .chunk_seconds = 1.0},
      AsrExecutorTiming{.slots = 1, .chunk_seconds = 0.75, .startup_seconds = 8.0},
  };
  require(choose_asr_batches(input, executors) == input,
          "starting a worker should not extend the expected finish");
}

void recurring_overhead_can_make_extra_batches_slower() {
  const AsrBatches input{{{0, 4}, {4, 4}, {8, 4}, {12, 1}}};
  std::array executors{
      AsrExecutorTiming{.slots = 1, .chunk_seconds = 1.0, .batch_overhead_seconds = 0.1},
      AsrExecutorTiming{.slots = 1, .chunk_seconds = 1.0, .batch_overhead_seconds = 0.1},
  };
  require(choose_asr_batches(input, executors) != input,
          "cheap leases should allow more even work");
  for (auto& executor : executors) {
    executor.batch_overhead_seconds = 8.0;
  }
  require(choose_asr_batches(input, executors) == input,
          "expensive leases should keep the larger existing batches");
}

void splitting_preserves_work_and_original_boundaries() {
  const AsrBatches input{{{0, 6}, {6, 2}}, {}, {{0, 4}, {4, 5}, {9, 1}}};
  const std::array local{AsrExecutorTiming{.slots = 1, .chunk_seconds = 1.0}};
  require(choose_asr_batches(input, local) == input,
          "one slot should keep the original partition");
  const std::vector<AsrExecutorTiming> fleet(11, local.front());
  const AsrBatches split = choose_asr_batches(input, fleet);
  require(split != input && split.size() == input.size(), "the fleet should split within works");
  for (std::size_t work = 0; work < split.size(); ++work) {
    std::uint64_t next = 0;
    for (const auto& batch : split[work]) {
      require(batch.first == next && batch.count > 0, "chunks must stay contiguous and ordered");
      next += batch.count;
      require(std::any_of(input[work].begin(), input[work].end(), [&](const auto& original) {
                return batch.first >= original.first && next <= original.first + original.count;
              }),
              "a split must never cross a previous time or byte boundary");
    }
    const auto& original = input[work];
    require(next == (original.empty() ? 0 : original.back().first + original.back().count),
            "no chunk can be skipped or repeated");
  }
}
}  // namespace

int main() {
  idle_slots_reduce_the_longest_batch();
  startup_can_make_leaving_a_worker_idle_faster();
  recurring_overhead_can_make_extra_batches_slower();
  splitting_preserves_work_and_original_boundaries();
}
