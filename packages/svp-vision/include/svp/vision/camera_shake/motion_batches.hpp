#pragma once

// Measures the camera's motion between every two consecutive motion rasters
// (frame_motion.hpp) off the scan's own thread. Rasters are gathered into
// batches; a background thread measures each batch's frame pairs in
// parallel on OpenCV's thread pool while the scan reads the next batch. Each
// pair is measured on its own, against the raster `span_frames` before its
// earlier frame (camera_shake_policy.hpp), so the motions do not depend on
// the batch size or the number of threads.

#include "svp/vision/camera_shake/frame_motion.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <vector>

namespace svp::vision::camera_shake {

class MotionBatches {
 public:
  // `span_frames` is background_span_frames() of the stream; 0 measures each
  // pair on its two frames alone.
  explicit MotionBatches(std::size_t span_frames);
  ~MotionBatches();
  MotionBatches(const MotionBatches&) = delete;
  MotionBatches& operator=(const MotionBatches&) = delete;

  // The next frame's motion raster (kMotionFrameBytes).
  void add(std::span<const std::uint8_t> raster);

  // Every frame's motion from the frame before it, in frame order; the first
  // frame has none. Rethrows what a measurement threw.
  [[nodiscard]] std::vector<FrameMotion> finish();

 private:
  struct Batch {
    // A batch starts with the last span_frames + 1 rasters of the batch
    // before, so every pair and its reference frame lie in one batch.
    std::vector<std::vector<std::uint8_t>> rasters;
    // The frame index of the first raster.
    std::size_t first_frame = 0;
    // The frame index of the later frame of the batch's first pair.
    std::size_t first_pair = 0;
  };

  void hand_over();
  void run();

  std::size_t span_frames_ = 0;
  Batch filling_;
  std::size_t frames_ = 0;
  std::vector<FrameMotion> motions_;

  std::mutex mutex_;
  std::condition_variable changed_;
  std::optional<Batch> waiting_;
  bool closing_ = false;
  std::exception_ptr error_;
  std::thread worker_;
};

}  // namespace svp::vision::camera_shake
