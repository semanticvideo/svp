#include "snapshot_cut.hpp"

#include "frame_pixels.hpp"

#include "svp/vision/face_capture/face_capture_policy.hpp"

#include <opencv2/imgproc.hpp>

namespace svp::vision::face_capture {
namespace {

// The square's pixels: the frame's own when the square lies inside it.
cv::Mat square_pixels(const cv::Mat& frame, const SnapshotSquare& square) {
  const cv::Rect wanted(static_cast<int>(square.x0), static_cast<int>(square.y0),
                        static_cast<int>(square.side), static_cast<int>(square.side));
  const cv::Rect inside = wanted & cv::Rect(0, 0, frame.cols, frame.rows);
  if (inside == wanted) return frame(wanted);
  cv::Mat pixels = cv::Mat::zeros(wanted.size(), frame.type());
  if (!inside.empty()) frame(inside).copyTo(pixels(inside - wanted.tl()));
  return pixels;
}

}  // namespace

std::vector<std::uint8_t> cut_snapshot(const FaceFrameView& frame, const SnapshotSquare& square) {
  const cv::Mat pixels = square_pixels(frame_pixels(frame), square);
  std::vector<std::uint8_t> snapshot(static_cast<std::size_t>(kSnapshotEdgePx) * kSnapshotEdgePx *
                                     pixels.elemSize());
  // resize() writes into this image because its size and type already fit.
  cv::Mat resized(kSnapshotEdgePx, kSnapshotEdgePx, pixels.type(), snapshot.data());
  cv::resize(pixels, resized, resized.size(), 0, 0,
             square.side > kSnapshotEdgePx ? cv::INTER_AREA : cv::INTER_LINEAR);
  return snapshot;
}

}  // namespace svp::vision::face_capture
