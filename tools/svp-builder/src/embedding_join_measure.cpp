#include "embedding_join_measure.hpp"

#include "svp/progress/measurement_log.hpp"

#include <nlohmann/json.hpp>

#include <string>

namespace svp::builder {

EmbeddingJoinMeasure::EmbeddingJoinMeasure()
    : enabled_(svp::progress::measurement_enabled()), last_(Clock::now()) {}

void EmbeddingJoinMeasure::mark(std::string_view phase, std::string_view category,
                                std::size_t rows) noexcept {
  if (!enabled_) {
    return;
  }
  try {
    const Clock::time_point now = Clock::now();
    nlohmann::json event{{"phase", std::string(phase)},
                         {"seconds", std::chrono::duration<double>(now - last_).count()},
                         {"rows", rows}};
    if (!category.empty()) {
      event["category"] = std::string(category);
    }
    last_ = now;
    svp::progress::measurement_log("embedding_join", event.dump());
  } catch (...) {
    // Diagnostics never affect the build.
  }
}

}  // namespace svp::builder
