#pragma once

#include <chrono>

namespace svp::exec::measure {

// Local receipt and the concurrent forward each have a thread-local scope.
// The connection merges send counters only after joining that forward.
// No protocol fields and no clock reads on uninstrumented paths.
using Clock = std::chrono::steady_clock;
inline double epoch() {
  return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

struct Times {
  double receive{}, send{}, decode_hash{}, encode_hash{};
  double stream_hash{};
  double cache_read{}, cache_hash{}, cache_write{}, write{}, verify{}, store{};
};
inline thread_local Times* active = nullptr;

struct FrameScope {
  Times times;
  explicit FrameScope(bool enabled) : previous(active), start(enabled ? epoch() : 0) {
    active = enabled ? &times : nullptr;
  }
  ~FrameScope() { active = previous; }

  void read_finished() {
    if (active) read_end = epoch();
  }

  Times* previous;
  double start;
  double read_end{};
};

struct Timer {
  explicit Timer(double Times::*field) : counter(active ? &(active->*field) : nullptr) {
    if (counter) start = Clock::now();
  }
  ~Timer() {
    if (counter) *counter += std::chrono::duration<double>(Clock::now() - start).count();
  }
  double* counter;
  Clock::time_point start;
};

}  // namespace svp::exec::measure
