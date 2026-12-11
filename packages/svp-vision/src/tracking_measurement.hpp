#pragma once

// Temporary tracking diagnostics. Accumulate on the window's own thread and
// write a single record after timing so that logging cannot disappear while
// another task temporarily redirects standard error.
#include <array>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <vector>

namespace svp::vision::tracking_measurement {

using Clock = std::chrono::steady_clock;

inline std::int64_t wall_us() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
}

inline std::int64_t thread_cpu_us() {
  timespec now{};
  if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now) != 0) return -1;
  using namespace std::chrono;
  return duration_cast<microseconds>(seconds(now.tv_sec) +
                                      nanoseconds(now.tv_nsec)).count();
}

enum class Bucket {
  pair, frame_prep, depth_regions, corners, sparse_flow, dense_flow,
  motion_fit_and_groups, merge, predict, box_match, mask, mask_lock,
  grabcut, depth_summary, embedding_prep, embedding_inference,
  embedding_match, track_update, region_record, detect_inference,
  depth_inference, count
};

inline constexpr std::array names{
    "pair", "frame_prep", "depth_regions", "corners", "sparse_flow",
    "dense_flow", "motion_fit_and_groups", "merge", "predict", "box_match",
    "mask", "mask_lock", "grabcut", "depth_summary", "embedding_prep",
    "embedding_inference", "embedding_match", "track_update", "region_record",
    "detect_inference", "depth_inference"};
static_assert(names.size() == static_cast<std::size_t>(Bucket::count));

struct Calls {
  std::int64_t total_us = 0;
  std::int64_t min_us = 0;
  std::int64_t max_us = 0;
  std::size_t count = 0;

  void add(std::int64_t elapsed) {
    if (count == 0 || elapsed < min_us) min_us = elapsed;
    if (elapsed > max_us) max_us = elapsed;
    total_us += elapsed;
    ++count;
  }
};

struct Frame {
  int index = -1;
  std::int64_t timestamp_us = 0;
  std::size_t detections = 0;
  std::size_t candidates = 0;
  std::size_t tracks_before = 0;
  std::size_t tracks_after = 0;
  std::array<Calls, names.size()> calls{};
};

struct Outlines {
  std::size_t batches = 0;
  int limit = 0;
  int peak = 0;
  int windows = 0;
  std::int64_t elapsed_us = 0;
  std::int64_t cpu_us = 0;
};

struct Window {
  Outlines outlines;
  Frame pre_tracker;
  std::vector<Frame> pairs;
};

inline thread_local Window* window = nullptr;
inline thread_local Frame* frame = nullptr;

class Context {
 public:
  explicit Context(Window& next)
      : previous_window_(window), previous_frame_(frame) {
    window = &next;
    frame = &next.pre_tracker;
  }

  ~Context() {
    window = previous_window_;
    frame = previous_frame_;
  }

  Context(const Context&) = delete;
  Context& operator=(const Context&) = delete;

 private:
  Window* previous_window_;
  Frame* previous_frame_;
};

class Timer {
 public:
  explicit Timer(Bucket bucket)
      : calls_(frame == nullptr ? nullptr
                               : &frame->calls[static_cast<std::size_t>(bucket)]),
        started_(calls_ == nullptr ? Clock::time_point{} : Clock::now()) {}

  ~Timer() { stop(); }
  Timer(const Timer&) = delete;
  Timer& operator=(const Timer&) = delete;

  void stop() {
    if (calls_ == nullptr) return;
    calls_->add(std::chrono::duration_cast<std::chrono::microseconds>(
        Clock::now() - started_).count());
    calls_ = nullptr;
  }

 private:
  Calls* calls_;
  Clock::time_point started_;
};

template <typename Work>
auto timed(Bucket bucket, Work&& work) {
  Timer timer(bucket);
  return work();
}

}  // namespace svp::vision::tracking_measurement
