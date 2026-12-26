#include "svp/vision/camera_shake/motion_batches.hpp"

#include <opencv2/core/utility.hpp>

#include <algorithm>

namespace svp::vision::camera_shake {
namespace {

// Frame pairs per batch: enough to keep every core of a large Mac busy for a
// while, while two batches of rasters (the one measured and the one filling)
// stay a few megabytes. Only speed depends on it.
constexpr std::size_t kBatchPairs = 64;

}  // namespace

MotionBatches::MotionBatches(std::size_t span_frames)
    : span_frames_(span_frames), worker_([this] { run(); }) {
  filling_.first_pair = 1;
}

MotionBatches::~MotionBatches() {
  {
    const std::lock_guard lock(mutex_);
    closing_ = true;
  }
  changed_.notify_all();
  if (worker_.joinable()) worker_.join();
}

void MotionBatches::add(std::span<const std::uint8_t> raster) {
  filling_.rasters.emplace_back(raster.begin(), raster.end());
  ++frames_;
  if (frames_ - filling_.first_pair >= kBatchPairs) hand_over();
}

void MotionBatches::hand_over() {
  Batch next;
  const std::size_t kept = std::min(filling_.rasters.size(), span_frames_ + 1);
  next.rasters.assign(filling_.rasters.end() - static_cast<std::ptrdiff_t>(kept),
                      filling_.rasters.end());
  next.first_frame = frames_ - kept;
  next.first_pair = frames_;
  {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return !waiting_.has_value() || error_; });
    if (error_) std::rethrow_exception(error_);
    waiting_ = std::move(filling_);
  }
  changed_.notify_all();
  filling_ = std::move(next);
}

void MotionBatches::run() {
  for (;;) {
    Batch batch;
    {
      std::unique_lock lock(mutex_);
      changed_.wait(lock, [this] { return waiting_.has_value() || closing_; });
      if (!waiting_) return;
      batch = std::move(*waiting_);
    }
    std::vector<FrameMotion> measured(batch.first_frame + batch.rasters.size() -
                                      batch.first_pair);
    try {
      cv::parallel_for_(cv::Range(0, static_cast<int>(measured.size())),
                        [&](const cv::Range& range) {
                          for (int i = range.start; i < range.end; ++i) {
                            const auto pair = static_cast<std::size_t>(i);
                            // Raster positions in the batch of the pair's
                            // earlier frame and of its reference frame.
                            const std::size_t earlier = batch.first_pair + pair - 1 -
                                                        batch.first_frame;
                            const bool referenced =
                                span_frames_ > 0 && earlier >= span_frames_;
                            const std::span<const std::uint8_t> reference =
                                referenced ? std::span<const std::uint8_t>(
                                                 batch.rasters[earlier - span_frames_])
                                           : std::span<const std::uint8_t>();
                            measured[pair] = measure_frame_motion(
                                batch.rasters[earlier], batch.rasters[earlier + 1], reference);
                          }
                        });
    } catch (...) {
      const std::lock_guard lock(mutex_);
      error_ = std::current_exception();
    }
    {
      const std::lock_guard lock(mutex_);
      const std::size_t first = batch.first_pair;
      if (motions_.size() < first + measured.size()) motions_.resize(first + measured.size());
      for (std::size_t i = 0; i < measured.size(); ++i) motions_[first + i] = measured[i];
      waiting_.reset();
    }
    changed_.notify_all();
  }
}

std::vector<FrameMotion> MotionBatches::finish() {
  if (frames_ > filling_.first_pair) hand_over();
  {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return !waiting_.has_value() || error_; });
    closing_ = true;
  }
  changed_.notify_all();
  worker_.join();
  if (error_) std::rethrow_exception(error_);
  std::vector<FrameMotion> motions = std::move(motions_);
  motions.resize(frames_);
  return motions;
}

}  // namespace svp::vision::camera_shake
