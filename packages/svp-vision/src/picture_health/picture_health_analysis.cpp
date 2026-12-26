#include "svp/vision/picture_health/picture_health_analysis.hpp"

#include "svp/vision/dense_scan/frame_signals.hpp"
#include "svp/vision/picture_health/flash_transitions.hpp"
#include "svp/vision/picture_health/held_picture.hpp"

#include <algorithm>

namespace svp::vision::picture_health {

PictureHealthResult analyze_picture_health(const media::MediaIngestPlan& plan,
                                           const std::filesystem::path& ffmpeg_path,
                                           const ScanProgress& progress) {
  PictureHealthResult result;
  result.frames_stated = plan.primary_video_stream.timing.frame_count;
  const std::size_t stated =
      result.frames_stated && *result.frames_stated > 0
          ? static_cast<std::size_t>(*result.frames_stated)
          : 0;

  result.flash_coincidence_frames =
      coincidence_frames(dense_scan::nominal_frame_duration_us(plan.primary_video_stream));

  dense_scan::FrameSignalExtractor signals;
  HeldPictureTracker held;
  FlashTransitionTracker flashes(result.flash_coincidence_frames);
  std::vector<PictureFrameMeasure> frames;
  if (stated > 0) frames.reserve(stated);
  const dense_scan::DenseScanResult scan = dense_scan::scan_every_frame(
      plan, ffmpeg_path, [&](const dense_scan::DenseScanFrame& frame) {
        frames.push_back(measure_picture(frame, signals.measure(frame), held.measure(frame)));
        flashes.add(frame);
        if (progress) progress(frame.index + 1, stated);
      });

  result.status = scan.status;
  result.scan_error = scan.error;
  result.frames_decoded = scan.frames_decoded;
  const std::vector<std::optional<FrameInterval>> intervals =
      frame_intervals(scan.frame_pts_us, scan.nominal_frame_duration_us);
  for (const std::optional<FrameInterval>& interval : intervals) {
    if (!interval) continue;
    ++result.frames_timed;
    if (!result.coverage) {
      result.coverage = interval;
    } else {
      result.coverage->end_us = interval->end_us;
    }
  }

  double luma = 0.0;
  result.luma_min = 1.0;
  for (const PictureFrameMeasure& frame : frames) {
    luma += frame.luma_mean;
    result.luma_min = std::min(result.luma_min, frame.luma_min);
    result.luma_max = std::max(result.luma_max, frame.luma_max);
  }
  result.luma_mean = luma / static_cast<double>(frames.size());
  result.flash_transitions = flashes.transitions().size();
  result.spans = find_picture_spans(frames, intervals, flashes.transitions());
  return result;
}

}  // namespace svp::vision::picture_health
