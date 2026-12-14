#pragma once

// SVP_MEASURE timings of the package embedding join's phases (tools/README.md,
// "Developer timing logs"). Diagnostic only: nothing here reaches staging or
// the package, and a process without SVP_MEASURE=1 collects nothing.

#include <chrono>
#include <cstddef>
#include <string_view>

namespace svp::builder {

class EmbeddingJoinMeasure {
 public:
  EmbeddingJoinMeasure();

  // Logs one `embedding_join` event for the phase that ends now: its wall
  // seconds since the previous mark and the rows it handled. `category` is
  // empty for phases that span every category.
  void mark(std::string_view phase, std::string_view category, std::size_t rows) noexcept;

 private:
  using Clock = std::chrono::steady_clock;
  bool enabled_ = false;
  Clock::time_point last_;
};

}  // namespace svp::builder
