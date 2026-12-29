#include "svp/vision/every_frame_analysis.hpp"

#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/dense_scan/frame_signals.hpp"
#include "svp/vision/dense_scan/scan_coverage.hpp"
#include "svp/vision/shot_detection/shot_boundary_detector.hpp"

namespace svp::vision {

EveryFrameAnalysis analyze_every_frame(const media::MediaIngestPlan& plan,
                                       const std::filesystem::path& ffmpeg_path,
                                       const ScanProgress& progress) {
  const media::VideoStreamProbe& stream = plan.primary_video_stream;
  const std::optional<std::int64_t> frames_stated = stream.timing.frame_count;
  const std::size_t stated =
      frames_stated && *frames_stated > 0 ? static_cast<std::size_t>(*frames_stated) : 0;
  const std::optional<std::int64_t> frame_duration_us =
      dense_scan::nominal_frame_duration_us(stream);

  dense_scan::FrameSignalExtractor signals;
  picture_health::PictureHealthAnalyzer picture_health(stream);
  shot_detection::ShotBoundaryDetector shots(frame_duration_us);
  const dense_scan::DenseScanResult scan = dense_scan::scan_every_frame(
      plan, ffmpeg_path, [&](const dense_scan::DenseScanFrame& frame) {
        const dense_scan::FrameSignals measured = signals.measure(frame);
        picture_health.add(frame, measured);
        shots.add(frame, measured);
        if (progress) progress(frame.index + 1, stated);
      });

  EveryFrameAnalysis analysis;
  analysis.picture_health = picture_health.finish(scan);
  analysis.shots.frame_rate_stated = frame_duration_us.has_value();
  analysis.shots.counts = shots.counts();
  analysis.shots.scan_coverage = dense_scan::scan_coverage_to_json(scan);
  const std::vector<shot_detection::Transition> boundaries = shots.finish();
  const std::int64_t duration_us = compute_media_duration_us(plan);
  if (duration_us > 0) {
    analysis.shots.shots =
        shot_detection::make_shots(boundaries, scan.frame_pts_us, shots.dark_frames(), duration_us);
  }
  return analysis;
}

}  // namespace svp::vision
