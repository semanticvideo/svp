#pragma once

// Runs the embedding join's units: at once where they infer with different
// models (EmbeddingUnitInference), one after another, in list order, where
// they share one. The join takes the results in its own order, so what it
// commits, and which failure it reports, is what running every unit in turn
// gives.

#include "embedding_categories/embedding_category_producer.hpp"

#include <chrono>
#include <future>
#include <map>
#include <span>
#include <vector>

namespace svp::builder {

struct EmbeddingUnitRun {
  svp::vision::EmbeddingGenerationResult result;
  // How long the unit's produce() took, whatever ran beside it.
  std::chrono::duration<double> elapsed{};
};

class EmbeddingUnitRuns {
 public:
  // Starts the units that infer. `units` and everything `inputs` refers to
  // must outlive this object.
  EmbeddingUnitRuns(std::span<const EmbeddingCategoryProducer* const> units,
                    const EmbeddingJoinInputs& inputs);
  // Waits for the units still running: none writes to staging afterwards.
  ~EmbeddingUnitRuns() = default;
  EmbeddingUnitRuns(const EmbeddingUnitRuns&) = delete;
  EmbeddingUnitRuns& operator=(const EmbeddingUnitRuns&) = delete;

  // `unit`'s run, once, rethrowing what its produce() threw. A unit that
  // infers nothing runs here. Once a unit has thrown, the units after it that
  // share its model do not run and must not be taken.
  [[nodiscard]] EmbeddingUnitRun take(const EmbeddingCategoryProducer& unit);

 private:
  EmbeddingJoinInputs inputs_;
  std::map<const EmbeddingCategoryProducer*, std::future<EmbeddingUnitRun>> runs_;
  // One per model in use; std::async's futures, so destroying them waits.
  std::vector<std::future<void>> lanes_;
};

}  // namespace svp::builder
