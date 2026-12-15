#include "embedding_categories/embedding_unit_runs.hpp"

#include "embedding_categories/embedding_join_shared.hpp"
#include "embedding_categories/embedding_join_text_request.hpp"

#include <array>
#include <exception>
#include <mutex>
#include <utility>

namespace svp::builder {
namespace {

constexpr std::array kInferences{EmbeddingUnitInference::text, EmbeddingUnitInference::vision};

struct PendingUnit {
  const EmbeddingCategoryProducer* unit = nullptr;
  std::promise<EmbeddingUnitRun> run;
};

EmbeddingUnitRun run_unit(const EmbeddingCategoryProducer& unit,
                          const EmbeddingJoinInputs& inputs) {
  const auto started = std::chrono::steady_clock::now();
  EmbeddingUnitRun run{.result = unit.produce(inputs), .elapsed = {}};
  run.elapsed = std::chrono::steady_clock::now() - started;
  return run;
}

void run_lane(std::vector<PendingUnit>& lane, const EmbeddingJoinInputs& inputs) {
  for (PendingUnit& pending : lane) {
    try {
      pending.run.set_value(run_unit(*pending.unit, inputs));
    } catch (...) {
      pending.run.set_exception(std::current_exception());
      return;
    }
  }
}

// The text units embed their texts in one loop each, so a build that embeds
// them on this Mac itself takes the inference turn for the whole lane.
void run_text_lane(std::vector<PendingUnit>& lane, const EmbeddingJoinInputs& inputs) {
  std::unique_lock turn(inputs.shared.inference(), std::defer_lock);
  if (!embedding_join_text_request(inputs).dispatcher) {
    turn.lock();
  }
  run_lane(lane, inputs);
  inputs.shared.release_text_model();
}

}  // namespace

EmbeddingUnitRuns::EmbeddingUnitRuns(std::span<const EmbeddingCategoryProducer* const> units,
                                     const EmbeddingJoinInputs& inputs)
    : inputs_(inputs) {
  for (const EmbeddingUnitInference inference : kInferences) {
    std::vector<PendingUnit> lane;
    for (const EmbeddingCategoryProducer* unit : units) {
      if (unit->inference != inference) continue;
      lane.push_back({.unit = unit, .run = {}});
      runs_.emplace(unit, lane.back().run.get_future());
    }
    if (lane.empty()) continue;
    lanes_.push_back(std::async(
        std::launch::async, [this, inference, lane = std::move(lane)]() mutable {
          if (inference == EmbeddingUnitInference::text) {
            run_text_lane(lane, inputs_);
          } else {
            run_lane(lane, inputs_);
          }
        }));
  }
}

EmbeddingUnitRun EmbeddingUnitRuns::take(const EmbeddingCategoryProducer& unit) {
  const auto found = runs_.find(&unit);
  return found == runs_.end() ? run_unit(unit, inputs_) : found->second.get();
}

}  // namespace svp::builder
