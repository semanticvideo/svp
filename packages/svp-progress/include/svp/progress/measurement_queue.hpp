#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <thread>

namespace svp::progress {

// Capture jobs own their inputs. A timed-out writer may finish its current
// operation after the producer returns, so jobs must never borrow build state.
class MeasurementQueue {
 public:
  explicit MeasurementQueue(std::function<void()> close = {});
  MeasurementQueue(const MeasurementQueue&) = delete;
  MeasurementQueue& operator=(const MeasurementQueue&) = delete;
  ~MeasurementQueue();

  bool available(std::size_t bytes = 0);
  bool submit(std::size_t bytes, std::function<bool()> write);
  void abandon() noexcept;
  void finish() noexcept;

 private:
  struct State;
  std::shared_ptr<State> state_;
  std::thread writer_;
};

}  // namespace svp::progress
