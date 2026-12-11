#include "svp/vision/noise_suppression.hpp"

#include "outline_silence.hpp"
#include "svp/core/process_stdio.hpp"
#include "tracking_measurement.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

#include <opencv2/core/utils/logger.hpp>

namespace svp::vision {

namespace {
std::atomic<bool> g_opencv_verbose{false};
}

void set_opencv_verbose(bool verbose) {
  g_opencv_verbose.store(verbose, std::memory_order_relaxed);
  cv::utils::logging::setLogLevel(
      verbose
          ? cv::utils::logging::LOG_LEVEL_INFO
          : cv::utils::logging::LOG_LEVEL_ERROR);
}

bool opencv_verbose() {
  return g_opencv_verbose.load(std::memory_order_relaxed);
}

}  // namespace svp::vision

namespace svp::vision::visual_entity_internal {
namespace {
// All state is protected by the process stdio mutex. A model suppressor can
// nest inside this interval: it holds that same mutex until it restores the
// already-quiet descriptor. Never hold the mutex while computing outlines.
std::size_t quiet_batches = 0;
int saved_stderr = -1;
std::condition_variable_any visible;
}  // namespace

OutlineSilence::OutlineSilence() {
  if (opencv_verbose()) return;
  tracking_measurement::Timer wait(tracking_measurement::Bucket::mask_lock);
  std::lock_guard lock(svp::core::process_stdio_suppression_mutex());
  wait.stop();
  if (quiet_batches == 0) {
    std::fflush(stderr);
    saved_stderr = dup(STDERR_FILENO);
    if (saved_stderr < 0) return;
    const int sink = open("/dev/null", O_WRONLY);
    const bool redirected = sink >= 0 && dup2(sink, STDERR_FILENO) >= 0;
    if (sink >= 0) close(sink);
    if (!redirected) {
      close(saved_stderr);
      saved_stderr = -1;
      return;
    }
  }
  ++quiet_batches;
  joined_ = true;
}

OutlineSilence::~OutlineSilence() {
  if (!joined_) return;
  std::lock_guard lock(svp::core::process_stdio_suppression_mutex());
  if (--quiet_batches == 0) {
    std::fflush(stderr);
    dup2(saved_stderr, STDERR_FILENO);
    close(saved_stderr);
    saved_stderr = -1;
    visible.notify_all();
  }
}

std::unique_lock<std::recursive_mutex> lock_visible_stderr() {
  std::unique_lock lock(svp::core::process_stdio_suppression_mutex());
  visible.wait(lock, [] { return quiet_batches == 0; });
  return lock;
}

}  // namespace svp::vision::visual_entity_internal
