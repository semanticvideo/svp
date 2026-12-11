#include "visual_entity_grabcut.hpp"

#include "outline_batch.hpp"
#include "outline_silence.hpp"

#include <algorithm>
#include <atomic>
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
  const auto start = Clock::now();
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
    const auto cpu = thread_cpu_us();
    const auto started = Clock::now();
    result.concurrent = ++running;
    bool succeeded = false;
    try {
      run_seeded_grabcut(image, mask, box, job.iterations);
      succeeded = true;
    } catch (...) {
      // Use exactly the same box fallback as the serial tracker.
    }
    --running;
    result.grabcut_us = elapsed(started);
    result.cpu_us = thread_cpu_us() - cpu;
    if (succeeded) {
      for (std::size_t i = 0; i < image.total(); ++i) {
        const auto label = mask.data[i];
        result.pixels[i] = label == cv::GC_FGD || label == cv::GC_PR_FGD;
      }
      result.mask_us = elapsed(start);
      return;
    }
  }
  cv::rectangle(binary, box, 1, cv::FILLED);
  result.mask_us = elapsed(start);
}

}  // namespace

ActiveWindow::ActiveWindow() { ++active_windows; }
ActiveWindow::~ActiveWindow() { --active_windows; }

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
  if (jobs_.size() >= static_cast<std::size_t>(limit_)) finish(regions);
}

void OutlineBatch::finish(std::vector<TrackedRegion>& regions) {
  if (jobs_.empty()) return;
  std::vector<OutlineResult> results(jobs_.size());
  std::atomic<int> running{0};
  const int count = static_cast<int>(jobs_.size());
  {
    OutlineSilence silence;
    // A window may have started while the group was being assembled.
    // Re-evaluate the host share immediately before dispatch, even at EOF.
    const int slots = std::max(1, active_windows.load());
    const int lanes = std::min(count, std::max(1, host_threads_ / slots));
    const auto start = Clock::now();
    // Use OpenCV's pool for the outer loop. Its nested parallel_for_ guard
    // runs k-means distance loops inline instead of creating a pool per box.
    cv::parallel_for_(cv::Range(0, lanes), [&](const cv::Range& range) {
      for (int lane = range.start; lane < range.end; ++lane) {
        for (int i = lane; i < count; i += lanes) {
          refine(jobs_[i], results[i], running);
        }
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
