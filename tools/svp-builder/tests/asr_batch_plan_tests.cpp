#include "engine/asr_batch_plan.hpp"

#include "calibration/asr_lease_probe.hpp"
#include "calibration/capacity_sweep.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <vector>

namespace {
using svp::builder::engine::AsrBatches;
using svp::builder::engine::AsrExecutorTiming;
using svp::builder::engine::choose_asr_batches;
constexpr std::uint64_t kCalibrationAudioBytes = 1'000'000;

void require(bool condition, std::string_view message) {
  if (!condition) {
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
  }
}

void measured_leases_reach_the_plan() {
  using namespace svp::builder;
  using calibration::AsrLeaseProbe;
  using Kind = svp::exec::AttemptEventKind;
  using namespace std::chrono_literals;
  const AsrLeaseProbe::Clock::time_point start{};
  svp::exec::InMemoryResultCommitSink sink;
  AsrLeaseProbe probe;
  const auto run = [&](std::string id, auto begin, auto duration, double chunks) {
    svp::exec::AttemptEvent event;
    event.task_id = id;
    event.lease_id = id;
    probe.observe(event, sink, start + begin);
    svp::exec::TaskSpec spec;
    spec.task_id = id;
    svp::exec::CommittedResult committed;
    committed.result.diagnostics["measure"] = {{"chunks_s", chunks}};
    sink.commit(spec, committed);
    event.kind = Kind::committed;
    probe.observe(event, sink, start + begin + duration);
  };
  run("warm", 0s, 3750ms, 2.0);
  require(!probe.costs(2, kCalibrationAudioBytes), "startup alone cannot predict repeat cost");
  run("repeat", 5s, 2250ms, 2.0);
  run("later", 10s, 10s, 1.0);
  calibration::CapacityCalibration measured;
  measured.slots = 1;
  measured.seconds_per_item = 1.125;
  measured.asr_costs = probe.costs(2, kCalibrationAudioBytes);
  const auto saved = calibration::capacity_calibration_to_json(measured);
  const auto read = calibration::capacity_calibration_from_json(saved);
  const DispatchedTypeCapacity local{.coordinator_slots = 1, .seconds_per_item = 1.5,
                                     .asr_costs = AsrBatchCosts{1.5, 1.0, 2, kCalibrationAudioBytes}};
  std::array workers{DispatchedWorkerCapacity{.slots = read.slots,
                                              .seconds_per_item = read.seconds_per_item,
                                              .asr_costs = read.asr_costs}};
  const auto timings = engine::asr_executor_timings(local, workers, kCalibrationAudioBytes);
  require(timings.size() == 2 && timings[0].chunk_seconds == 1.0 &&
              timings[0].batch_overhead_seconds == 1.0 && timings[0].startup_seconds == 0.0 &&
              timings[1].chunk_seconds == 1.0 && timings[1].startup_seconds == 1.5 &&
              timings[1].batch_overhead_seconds == 0.25,
          "subtract chunk time, charge each Mac's repeat once and only the worker's startup");
  const AsrBatches original{{{0, 6}}};
  require(choose_asr_batches(original, timings) != original, "measurements should allow a split");
  const auto large_audio = engine::asr_executor_timings(local, workers, 8 * kCalibrationAudioBytes);
  require(large_audio.back().startup_seconds > timings.back().startup_seconds &&
              choose_asr_batches(original, large_audio) == original,
          "the measured startup estimate scales up when more WAV bytes must travel");
  workers[0].asr_costs->first_seconds += 6.0;
  require(choose_asr_batches(original, engine::asr_executor_timings(local, workers,
                                                                  kCalibrationAudioBytes)) == original,
          "a longer measured worker startup must change the plan");
  workers[0].asr_costs->first_seconds = 0.125;
  require(engine::asr_executor_timings(local, workers, kCalibrationAudioBytes).back().startup_seconds == 0.0,
          "a noisy repeat cannot make startup negative");
}

void missing_measurements_keep_original_batches() {
  using namespace svp::builder;
  const AsrBatches original{{{0, 8}}};
  DispatchedTypeCapacity local{.coordinator_slots = 1, .seconds_per_item = 1.0,
                               .asr_costs = AsrBatchCosts{0.25, 0.25, 1, kCalibrationAudioBytes}};
  const DispatchedWorkerCapacity ready{.slots = 1, .seconds_per_item = 1.0,
                                      .asr_costs = local.asr_costs};
  std::vector<DispatchedWorkerCapacity> workers;
  const auto plan = [&] {
    return choose_asr_batches(original, engine::asr_executor_timings(local, workers,
                                                                    kCalibrationAudioBytes));
  };
  require(plan() == original, "one Mac needs no worker measurements");
  local.coordinator_slots = 2;
  require(plan() == original, "an unreported worker fleet must keep the original partition");
  workers.push_back(ready);
  workers.emplace_back();
  require(plan() != original, "an unavailable worker is not part of the estimate");
  workers.back().slots = 1;
  workers.back().seconds_per_item = 1.0;
  require(plan() == original, "one unmeasured ready worker prevents speculative splitting");
  workers.back().asr_costs = AsrBatchCosts{1.0, 2.0, 1, kCalibrationAudioBytes};
  require(plan() == original, "a nonpositive inferred chunk time is unusable");
  workers.back() = ready;
  calibration::CapacityCalibration rate_only;
  rate_only.slots = 1;
  rate_only.seconds_per_item = 1.0;
  auto cached = calibration::capacity_calibration_to_json(rate_only);
  local.asr_costs = calibration::capacity_calibration_from_json(cached).asr_costs;
  require(plan() == original, "a rate-only local record keeps the existing partition");
  cached["asr_costs"] = {{"repeat_seconds", 0.25}};
  require(!calibration::capacity_calibration_from_json(cached).asr_costs,
          "a partial record must not turn missing measurements into zeroes");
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
  measured_leases_reach_the_plan();
  missing_measurements_keep_original_batches();
  idle_slots_reduce_the_longest_batch();
  startup_can_make_leaving_a_worker_idle_faster();
  recurring_overhead_can_make_extra_batches_slower();
  splitting_preserves_work_and_original_boundaries();
}
