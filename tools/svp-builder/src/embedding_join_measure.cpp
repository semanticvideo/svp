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
    const double seconds = std::chrono::duration<double>(now - last_).count();
    last_ = now;
    log(phase, category, rows, seconds);
  } catch (...) {
    // Diagnostics never affect the build.
  }
}

void EmbeddingJoinMeasure::unit(std::string_view category, std::size_t rows,
                                double seconds) noexcept {
  if (!enabled_) {
    return;
  }
  try {
    log("unit", category, rows, seconds);
  } catch (...) {
    // Diagnostics never affect the build.
  }
}

void EmbeddingJoinMeasure::log(std::string_view phase, std::string_view category,
                               std::size_t rows, double seconds) {
  nlohmann::json event{
      {"phase", std::string(phase)}, {"seconds", seconds}, {"rows", rows}};
  if (!category.empty()) {
    event["category"] = std::string(category);
  }
  svp::progress::measurement_log("embedding_join", event.dump());
}

}  // namespace svp::builder
