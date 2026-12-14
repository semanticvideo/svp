#include "svp/progress/measurement_queue.hpp"

#include "measurement_capture_policy.hpp"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <utility>

namespace svp::progress {
namespace {

std::atomic<std::size_t> remaining_queue_bytes = detail::kCaptureQueueBytes;

bool reserve_queue_bytes(std::size_t bytes) {
  auto available = remaining_queue_bytes.load(std::memory_order_relaxed);
  while (bytes <= available) {
    if (remaining_queue_bytes.compare_exchange_weak(available, available - bytes,
                                                     std::memory_order_relaxed)) return true;
  }
  return false;
}

}  // namespace

struct MeasurementQueue::State {
  struct Job {
    std::size_t bytes;
    std::function<bool()> write;
  };

  explicit State(std::function<void()> cleanup) : close(std::move(cleanup)) {}

  void fail() {
    failed = true;
    for (const Job& job : pending) {
      remaining_queue_bytes.fetch_add(job.bytes, std::memory_order_relaxed);
    }
    pending.clear();
    changed.notify_all();
  }

  void run() noexcept {
    std::unique_lock lock(mutex);
    for (;;) {
      changed.wait(lock, [&] { return failed || closing || !pending.empty(); });
      if (failed || pending.empty()) break;
      auto job = std::move(pending.front());
      pending.pop_front();
      lock.unlock();
      bool written = false;
      try { written = job.write(); } catch (...) { /* Drop incomplete captures. */ }
      job.write = {};
      lock.lock();
      remaining_queue_bytes.fetch_add(job.bytes, std::memory_order_relaxed);
      if (!written) fail();
    }
    lock.unlock();
    try { if (close) close(); } catch (...) { /* No diagnostic work remains. */ }
    lock.lock();
    finished = true;
    changed.notify_all();
  }

  std::mutex mutex;
  const std::function<void()> close;
  std::condition_variable changed;
  std::deque<Job> pending;
  bool failed = false;
  bool closing = false;
  bool finished = false;
};

MeasurementQueue::MeasurementQueue(std::function<void()> close)
    : state_(std::make_shared<State>(std::move(close))) {}

MeasurementQueue::~MeasurementQueue() {
  abandon();
  if (writer_.joinable()) writer_.detach();
}

bool MeasurementQueue::available(std::size_t bytes) {
  const std::lock_guard lock(state_->mutex);
  if (state_->failed || state_->closing) return false;
  if (bytes <= remaining_queue_bytes.load(std::memory_order_relaxed)) return true;
  state_->fail();
  return false;
}

bool MeasurementQueue::submit(std::size_t bytes, std::function<bool()> write) {
  const std::lock_guard lock(state_->mutex);
  if (state_->failed || state_->closing) return false;
  if (!writer_.joinable()) writer_ = std::thread([state = state_] { state->run(); });
  const auto charge = std::max(bytes, sizeof(State::Job));
  if (!reserve_queue_bytes(charge)) {
    state_->fail();
    return false;
  }
  try {
    state_->pending.push_back({charge, std::move(write)});
  } catch (...) {
    remaining_queue_bytes.fetch_add(charge, std::memory_order_relaxed);
    throw;
  }
  state_->changed.notify_one();
  return true;
}

void MeasurementQueue::abandon() noexcept {
  const std::lock_guard lock(state_->mutex);
  state_->fail();
}

void MeasurementQueue::finish() noexcept {
  if (!writer_.joinable()) return;
  std::unique_lock lock(state_->mutex);
  state_->closing = true;
  state_->changed.notify_one();
  const bool settled = state_->changed.wait_for(lock, detail::kCaptureDrainLimit,
                                                 [&] { return state_->finished || state_->failed; });
  if (!settled) detail::capture_disk_stalled.store(true, std::memory_order_relaxed);
  if (state_->finished) {
    lock.unlock();
    writer_.join();
  } else {
    state_->fail();
    writer_.detach();
  }
}

}  // namespace svp::progress
