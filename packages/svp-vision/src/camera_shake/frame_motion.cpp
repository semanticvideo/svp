#include "svp/vision/camera_shake/frame_motion.hpp"

#include "svp/vision/camera_shake/camera_shake_policy.hpp"
#include "svp/vision/dense_scan/dense_scan_policy.hpp"

#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/video/tracking.hpp>

#include <cmath>
#include <optional>
#include <stdexcept>
#include <vector>

namespace svp::vision::camera_shake {
namespace {

using dense_scan::kMotionRasterHeight;
using dense_scan::kMotionRasterWidth;

cv::Mat raster(std::span<const std::uint8_t> bytes) {
  if (bytes.size() != dense_scan::kMotionFrameBytes) {
    throw std::invalid_argument("a motion raster has the wrong size");
  }
  // OpenCV reads the bytes in place and never writes them.
  return {kMotionRasterHeight, kMotionRasterWidth, CV_8UC1,
          const_cast<std::uint8_t*>(bytes.data())};
}

// The strongest corners of each grid cell, in raster coordinates.
std::vector<cv::Point2f> grid_points(const cv::Mat& image) {
  std::vector<cv::Point2f> points;
  std::vector<cv::Point2f> found;
  for (int row = 0; row < kGridCellsHigh; ++row) {
    const int top = row * kMotionRasterHeight / kGridCellsHigh;
    const int bottom = (row + 1) * kMotionRasterHeight / kGridCellsHigh;
    for (int column = 0; column < kGridCellsWide; ++column) {
      const int left = column * kMotionRasterWidth / kGridCellsWide;
      const int right = (column + 1) * kMotionRasterWidth / kGridCellsWide;
      cv::goodFeaturesToTrack(image(cv::Range(top, bottom), cv::Range(left, right)), found,
                              kPointsPerCell, kCornerQuality, kPointSpacingPx, cv::noArray(),
                              kCornerBlockPx, /*useHarrisDetector=*/false);
      for (const cv::Point2f& point : found) {
        points.emplace_back(point.x + static_cast<float>(left), point.y + static_cast<float>(top));
      }
    }
  }
  return points;
}

// Where each point is found in another frame, or nothing when it is lost:
// a point is followed there and back again, and one that does not return to
// within kRoundTripLimitPx of where it started was lost, as at an edge that
// slides along itself or behind something that moves.
std::vector<std::optional<cv::Point2f>> track(const cv::Mat& from, const cv::Mat& to,
                                              const std::vector<cv::Point2f>& points) {
  const cv::Size window(kTrackWindowPx, kTrackWindowPx);
  const cv::TermCriteria stop(cv::TermCriteria::COUNT | cv::TermCriteria::EPS,
                              kTrackIterations, kTrackPrecisionPx);
  std::vector<cv::Point2f> forward;
  std::vector<cv::Point2f> back;
  std::vector<unsigned char> found_forward;
  std::vector<unsigned char> found_back;
  std::vector<float> error;
  cv::calcOpticalFlowPyrLK(from, to, points, forward, found_forward, error, window,
                           kTrackPyramidLevels, stop, 0, kTrackMinEigenvalue);
  cv::calcOpticalFlowPyrLK(to, from, forward, back, found_back, error, window,
                           kTrackPyramidLevels, stop, 0, kTrackMinEigenvalue);
  std::vector<std::optional<cv::Point2f>> found(points.size());
  for (std::size_t i = 0; i < points.size(); ++i) {
    if (found_forward[i] == 0 || found_back[i] == 0) continue;
    if (cv::norm(back[i] - points[i]) > kRoundTripLimitPx) continue;
    found[i] = forward[i];
  }
  return found;
}

struct Matches {
  std::vector<cv::Point2f> from;
  std::vector<cv::Point2f> to;
};

cv::Mat fit(const Matches& matches, cv::OutputArray inliers = cv::noArray()) {
  return cv::estimateAffinePartial2D(matches.from, matches.to, inliers, cv::RANSAC,
                                     kFitTolerancePx, kFitIterations, kFitConfidence,
                                     kFitRefineIterations);
}

// The points that follow one similarity motion from the earlier frame back
// to the reference frame (camera_shake_policy.hpp), or nothing when too few
// do.
std::optional<std::vector<bool>> background(const cv::Mat& from, const cv::Mat& reference,
                                            const std::vector<cv::Point2f>& points,
                                            const std::vector<bool>& usable) {
  const std::vector<std::optional<cv::Point2f>> back = track(from, reference, points);
  Matches matches;
  std::vector<std::size_t> index;
  for (std::size_t i = 0; i < points.size(); ++i) {
    if (!usable[i] || !back[i]) continue;
    matches.from.push_back(points[i]);
    matches.to.push_back(*back[i]);
    index.push_back(i);
  }
  if (matches.from.size() < kMinimumTrackedPoints) return std::nullopt;
  std::vector<unsigned char> inliers;
  if (fit(matches, inliers).empty()) return std::nullopt;
  std::vector<bool> chosen(points.size(), false);
  std::size_t count = 0;
  for (std::size_t k = 0; k < index.size(); ++k) {
    if (inliers[k] == 0) continue;
    chosen[index[k]] = true;
    ++count;
  }
  if (count < kMinimumTrackedPoints) return std::nullopt;
  return chosen;
}

std::size_t agreeing(const cv::Mat& motion, const Matches& matches) {
  std::size_t count = 0;
  for (std::size_t i = 0; i < matches.from.size(); ++i) {
    const cv::Point2f& p = matches.from[i];
    const double x = motion.at<double>(0, 0) * p.x + motion.at<double>(0, 1) * p.y +
                     motion.at<double>(0, 2);
    const double y = motion.at<double>(1, 0) * p.x + motion.at<double>(1, 1) * p.y +
                     motion.at<double>(1, 2);
    if (std::hypot(x - matches.to[i].x, y - matches.to[i].y) <= kAgreementTolerancePx) ++count;
  }
  return count;
}

}  // namespace

FrameMotion measure_frame_motion(std::span<const std::uint8_t> earlier,
                                 std::span<const std::uint8_t> later,
                                 std::span<const std::uint8_t> reference) {
  const cv::Mat from = raster(earlier);
  const cv::Mat to = raster(later);
  const std::vector<cv::Point2f> points = grid_points(from);
  if (points.size() < kMinimumTrackedPoints) return {};
  const std::vector<std::optional<cv::Point2f>> ahead = track(from, to, points);
  std::vector<bool> tracked(points.size());
  Matches all;
  for (std::size_t i = 0; i < points.size(); ++i) {
    tracked[i] = ahead[i].has_value();
    if (!tracked[i]) continue;
    all.from.push_back(points[i]);
    all.to.push_back(*ahead[i]);
  }
  if (all.from.size() < kMinimumTrackedPoints) return {};

  std::optional<std::vector<bool>> chosen;
  if (!reference.empty()) chosen = background(from, raster(reference), points, tracked);
  Matches used;
  if (chosen) {
    for (std::size_t i = 0; i < points.size(); ++i) {
      if (!(*chosen)[i]) continue;
      used.from.push_back(points[i]);
      used.to.push_back(*ahead[i]);
    }
  }
  const cv::Mat motion = fit(chosen ? used : all);
  if (motion.empty()) return {};
  // Agreement is judged over every tracked point, so a second motion that
  // many points follow, such as an on-screen panel sliding, leaves the frame
  // unmeasured even when the background agrees with itself.
  if (agreeing(motion, all) * kAgreementDenominator < all.from.size() * kAgreementNumerator) {
    return {};
  }

  const double a = motion.at<double>(0, 0);
  const double b = motion.at<double>(1, 0);
  const double centre_x = kMotionRasterWidth / 2.0;
  const double centre_y = kMotionRasterHeight / 2.0;
  const double moved_x =
      a * centre_x + motion.at<double>(0, 1) * centre_y + motion.at<double>(0, 2);
  const double moved_y =
      b * centre_x + motion.at<double>(1, 1) * centre_y + motion.at<double>(1, 2);
  return FrameMotion{
      .measured = true,
      .shift_x = (moved_x - centre_x) / kMotionRasterWidth,
      .shift_y = (moved_y - centre_y) / kMotionRasterHeight,
      .log_scale = std::log(std::hypot(a, b)),
      .rotation = std::atan2(b, a),
  };
}

}  // namespace svp::vision::camera_shake
