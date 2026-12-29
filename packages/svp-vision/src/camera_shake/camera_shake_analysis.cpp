#include "svp/vision/camera_shake/camera_shake_analysis.hpp"

#include "svp/vision/camera_shake/camera_shake_policy.hpp"
#include "svp/vision/camera_shake/rising_frames.hpp"
#include "svp/vision/dense_scan/dense_scan_policy.hpp"

#include <algorithm>

namespace svp::vision::camera_shake {
namespace {

// The display aspect ratio the source states; a source that states none is
// taken at the shape of the raster it is scanned on.
double display_aspect_ratio(const media::MediaIngestPlan& plan) {
  const media::DisplayGeometry& display = plan.canonical_raster.display;
  if (display.display_width_units > 0 && display.display_height_units > 0) {
    return static_cast<double>(display.display_width_units) /
           static_cast<double>(display.display_height_units);
  }
  return static_cast<double>(dense_scan::kMotionRasterWidth) /
         static_cast<double>(dense_scan::kMotionRasterHeight);
}

// The stretches of one shot: runs of its frames that are timed, on the
// forward timeline, and neither black nor inside a transition.
std::vector<Stretch> shot_stretches(const shot_detection::DetectedShot& shot,
                                    const std::vector<std::optional<std::int64_t>>& times,
                                    const std::vector<bool>& excluded) {
  std::vector<Stretch> stretches;
  std::optional<Stretch> current;
  for (std::size_t f = shot.first_frame; f <= shot.last_frame && f < times.size(); ++f) {
    const bool usable = times[f].has_value() && !excluded[f];
    const bool continues = usable && current && *times[f] > *times[current->last_frame];
    if (continues) {
      current->last_frame = f;
      continue;
    }
    if (current) stretches.push_back(*current);
    current.reset();
    if (usable) current = Stretch{.first_frame = f, .last_frame = f};
  }
  if (current) stretches.push_back(*current);
  return stretches;
}

}  // namespace

CameraShakeAnalyzer::CameraShakeAnalyzer(const media::MediaIngestPlan& plan)
    : display_aspect_ratio_(display_aspect_ratio(plan)),
      background_span_frames_(background_span_frames(
          dense_scan::nominal_frame_duration_us(plan.primary_video_stream))),
      motions_(background_span_frames_) {}

void CameraShakeAnalyzer::add(const dense_scan::DenseScanFrame& frame) {
  motions_.add(frame.motion);
}

CameraShakeResult CameraShakeAnalyzer::finish(
    const dense_scan::DenseScanResult& scan,
    const std::vector<shot_detection::DetectedShot>& shots,
    const std::vector<shot_detection::Transition>& transitions,
    const std::vector<bool>& dark_frames) {
  // motions[i] is the motion from frame i - 1 to frame i; frame 0 has none.
  const std::vector<FrameMotion> motions = motions_.finish();
  CameraShakeResult result;
  result.status = scan.status;
  result.scan_error = scan.error;
  result.frames_decoded = scan.frames_decoded;
  result.display_aspect_ratio = display_aspect_ratio_;
  result.background_span_frames = background_span_frames_;
  for (const std::optional<std::int64_t>& time : scan.frame_pts_us) {
    if (time) ++result.frames_timed;
  }
  result.coverage = picture_health::scan_range(
      picture_health::frame_intervals(scan.frame_pts_us, scan.nominal_frame_duration_us));

  std::vector<bool> excluded(scan.frame_pts_us.size(), false);
  for (std::size_t f = 0; f < excluded.size() && f < dark_frames.size(); ++f) {
    excluded[f] = dark_frames[f];
  }
  // A frame whose time repeats, comes before a frame decoded earlier, or
  // jumps past the frames after it has no place on a path that runs forward
  // in time, and its interval would overlap another frame's: it is left out,
  // and only it, so the frames on either side are still measured and every
  // frame kept starts after the end of every kept frame before it. Frames
  // last until the next kept frame, so the frame before a jump does not
  // reach to it.
  const std::vector<bool> rising = rising_frames(scan.frame_pts_us);
  std::vector<std::optional<std::int64_t>> timeline = scan.frame_pts_us;
  for (std::size_t f = 0; f < excluded.size(); ++f) {
    if (timeline[f] && !rising[f]) {
      excluded[f] = true;
      timeline[f].reset();
    }
  }
  const std::vector<std::optional<picture_health::FrameInterval>> intervals =
      picture_health::frame_intervals(timeline, scan.nominal_frame_duration_us);
  for (const shot_detection::Transition& transition : transitions) {
    for (std::size_t f = transition.first; f <= transition.last && f < excluded.size(); ++f) {
      excluded[f] = true;
    }
  }

  const PictureAngles angles = picture_angles(display_aspect_ratio_);
  for (const shot_detection::DetectedShot& shot : shots) {
    std::vector<CameraPath> paths;
    for (const Stretch& stretch : shot_stretches(shot, scan.frame_pts_us, excluded)) {
      if (std::optional<CameraPath> path =
              camera_path(motions, scan.frame_pts_us, stretch, angles)) {
        paths.push_back(std::move(*path));
      }
    }
    std::vector<const CameraPath*> measured;
    for (const CameraPath& path : paths) {
      measured.push_back(&path);
      result.frames_measured += path.times_us.size();
      const auto known = static_cast<std::size_t>(
          std::count(path.pair_measured.begin(), path.pair_measured.end(), true));
      result.pairs_measured += known;
      result.pairs_filled += path.pair_measured.size() - known;
      for (ShakeSpan& span : shake_spans(path, intervals, angles)) {
        result.spans.push_back(std::move(span));
      }
    }
    result.shot_motions.push_back(dominant_motion(measured, angles));
  }
  std::stable_sort(result.spans.begin(), result.spans.end(),
                   [](const ShakeSpan& a, const ShakeSpan& b) { return a.start_us < b.start_us; });
  return result;
}

}  // namespace svp::vision::camera_shake
