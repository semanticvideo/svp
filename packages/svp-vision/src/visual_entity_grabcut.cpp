#include "visual_entity_grabcut.hpp"

#include "outline_batch.hpp"
#include "outline_silence.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <numeric>
#include <opencv2/imgproc.hpp>

namespace svp::vision::visual_entity_internal {
namespace {

class ThreadRngRestore {
 public:
  ThreadRngRestore() : saved_(cv::theRNG()) {}
  ~ThreadRngRestore() { cv::theRNG() = saved_; }
  ThreadRngRestore(const ThreadRngRestore&) = delete;
  ThreadRngRestore& operator=(const ThreadRngRestore&) = delete;

 private:
  cv::RNG saved_;
};

}  // namespace

void run_seeded_grabcut(const cv::Mat& image,
                        cv::Mat& mask,
                        const cv::Rect& box,
                        int iterations) {
  const ThreadRngRestore restore;
  cv::theRNG() = cv::RNG(kGrabCutRngSeed);
  cv::Mat background_model;
  cv::Mat foreground_model;
  cv::grabCut(image, mask, box, background_model, foreground_model, iterations,
              cv::GC_INIT_WITH_RECT);
}

namespace {
using namespace tracking_measurement;
std::atomic<int> active_windows{0};
std::mutex outline_lane_mutex;
std::condition_variable outline_lane_available;
int outline_lanes_in_use = 0;

// Queue several waves of jobs so a lane that finishes a cheap mask can
// help while another lane is still on a large cut. Each wave retains one
// more frame reference per lane, and deeper queues gave little further
// gain in window measurements, so the queue stays a small multiple of the
// lane count on any core count. Only the existing lane limit can allocate
// GrabCut scratch. Masks do not depend on this value: every call is seeded
// and writes to its own region.
constexpr std::size_t kQueuedOutlinesPerLane = 4;

struct OutlineResult {
  std::vector<std::uint8_t> pixels;
  std::int64_t grabcut_us = -1;
  std::int64_t mask_us = 0;
  std::int64_t cpu_us = 0;
  int concurrent = 0;
};

std::int64_t elapsed(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::microseconds>(
      Clock::now() - start).count();
}

void refine(const OutlineJob& job, OutlineResult& result, std::atomic<int>& running) {
  const bool measure = job.measurement != nullptr;
  const auto start = measure ? Clock::now() : Clock::time_point{};
  const cv::Rect& box = job.box;
  const auto& image = job.image;
  result.pixels.resize(image.total());
  cv::Mat binary(image.size(), CV_8UC1, result.pixels.data());
  // Retain the tracker's rectangle fallback for boxes without an interior
  // and for GrabCut failures (e.g. no background outside a full-frame box).
  constexpr int kMinimumBoxSide = 2;
  if (!image.empty() && box.width >= kMinimumBoxSide && box.height >= kMinimumBoxSide &&
      (box & cv::Rect({}, image.size())) == box) {
    // GC_INIT_WITH_RECT initializes every pixel, including the background.
    cv::Mat mask(image.size(), CV_8UC1);
    const auto cpu = measure ? thread_cpu_us() : 0;
    const auto started = measure ? Clock::now() : Clock::time_point{};
    if (measure) result.concurrent = ++running;
    bool succeeded = false;
    try {
      run_seeded_grabcut(image, mask, box, job.iterations);
      succeeded = true;
    } catch (...) {
      // Use exactly the same box fallback as the serial tracker.
    }
    if (measure) {
      --running;
      result.grabcut_us = elapsed(started);
      result.cpu_us = thread_cpu_us() - cpu;
    }
    if (succeeded) {
      for (std::size_t i = 0; i < image.total(); ++i) {
        const auto label = mask.data[i];
        result.pixels[i] = label == cv::GC_FGD || label == cv::GC_PR_FGD;
      }
      if (measure) result.mask_us = elapsed(start);
      return;
    }
  }
  cv::rectangle(binary, box, 1, cv::FILLED);
  if (measure) result.mask_us = elapsed(start);
}

}  // namespace

ActiveWindow::ActiveWindow() { ++active_windows; }
ActiveWindow::~ActiveWindow() { --active_windows; }

OutlineLanes::OutlineLanes(int desired, int host_threads) {
  std::unique_lock lock(outline_lane_mutex);
  outline_lane_available.wait(lock, [&] { return outline_lanes_in_use < host_threads; });
  count_ = std::min(desired, host_threads - outline_lanes_in_use);
  outline_lanes_in_use += count_;
}

OutlineLanes::~OutlineLanes() {
  {
    const std::lock_guard lock(outline_lane_mutex);
    outline_lanes_in_use -= count_;
  }
  outline_lane_available.notify_all();
}

OutlineBatch::OutlineBatch(int planned_threads) {
  // Reuse the window's embedding CPU allowance while that model is idle.
  // The distributed plan may come from a larger coordinator. Cap it using
  // this host's topology and OpenCV's own pool, without changing global state.
  const auto host = models::detect_host_cpu_topology();
  const int local = std::max(1, static_cast<int>(host.logical_cpus));
  const int plan = planned_threads > 0 ? planned_threads : local;
  host_threads_ = std::max(1, std::min(local, cv::getNumThreads()));
  limit_ = std::min(host_threads_, plan);
}

void OutlineBatch::append(OutlineJob job, std::vector<TrackedRegion>& regions) {
  jobs_.push_back(std::move(job));
  const auto capacity =
      limit_ == 1 ? 1 : static_cast<std::size_t>(limit_) * kQueuedOutlinesPerLane;
  if (jobs_.size() >= capacity) finish(regions);
}

void OutlineBatch::finish(std::vector<TrackedRegion>& regions) {
  if (jobs_.empty()) return;
  std::vector<OutlineResult> results(jobs_.size());
  std::atomic<int> running{0};
  const int count = static_cast<int>(jobs_.size());
  {
    // A window may have started while the group was being assembled.
    // Re-evaluate the host share immediately before dispatch, even at EOF.
    const int slots = std::max(1, active_windows.load());
    const int desired = std::min({count, limit_, std::max(1, host_threads_ / slots)});
    const OutlineLanes reservation(desired, host_threads_);
    const int lanes = reservation.count();
    const OutlineSilence silence;
    const auto start = window ? Clock::now() : Clock::time_point{};
    std::vector<int> order(count);
    std::iota(order.begin(), order.end(), 0);
    // Start the cuts likely to take longest. The iteration count gives
    // the number of graph passes, and the box bounds the area max-flow
    // can relabel. Seeded calls leave the RNG state as they found it.
    std::stable_sort(order.begin(), order.end(), [&](int left, int right) {
      const auto& a = jobs_[left];
      const auto& b = jobs_[right];
      if (a.iterations != b.iterations) return a.iterations > b.iterations;
      return static_cast<std::int64_t>(a.box.width) * a.box.height >
             static_cast<std::int64_t>(b.box.width) * b.box.height;
    });
    std::atomic<int> next{0};
    // Use OpenCV's pool for the outer loop. Its nested parallel_for_ guard
    // runs k-means distance loops inline instead of creating a pool per box.
    cv::parallel_for_(cv::Range(0, lanes), [&](const cv::Range&) {
      for (int index = next.fetch_add(1, std::memory_order_relaxed); index < count;
           index = next.fetch_add(1, std::memory_order_relaxed)) {
        const int job = order[index];
        refine(jobs_[job], results[job], running);
      }
    });
    if (window) {
      auto& stats = window->outlines;
      stats.elapsed_us += elapsed(start);
      ++stats.batches;
      stats.limit = std::max(stats.limit, lanes);
      stats.windows = std::max(stats.windows, slots);
    }
  }
  // Only this thread touches regions and per-frame measurements. Region
  // indices survive vector reallocations. Frame storage was reserved up front.
  for (int i = 0; i < count; ++i) {
    const auto& job = jobs_[i];
    auto& result = results[i];
    regions[job.region].mask_pixels = std::move(result.pixels);
    if (job.measurement) {
      auto& calls = job.measurement->calls;
      calls[static_cast<std::size_t>(Bucket::mask)].add(result.mask_us);
      if (result.grabcut_us >= 0) {
        calls[static_cast<std::size_t>(Bucket::grabcut)].add(result.grabcut_us);
      }
    }
    if (window) {
      window->outlines.cpu_us += result.cpu_us;
      window->outlines.peak = std::max(window->outlines.peak, result.concurrent);
    }
  }
  jobs_.clear();
}

}  // namespace svp::vision::visual_entity_internal
