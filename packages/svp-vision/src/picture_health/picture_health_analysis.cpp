#include "svp/vision/picture_health/picture_health_analysis.hpp"

#include <algorithm>

namespace svp::vision::picture_health {

PictureHealthAnalyzer::PictureHealthAnalyzer(const media::VideoStreamProbe& stream)
    : flashes_(coincidence_frames(dense_scan::nominal_frame_duration_us(stream))) {
  result_.frames_stated = stream.timing.frame_count;
  result_.flash_coincidence_frames =
      coincidence_frames(dense_scan::nominal_frame_duration_us(stream));
  if (result_.frames_stated && *result_.frames_stated > 0) {
    frames_.reserve(static_cast<std::size_t>(*result_.frames_stated));
  }
}

void PictureHealthAnalyzer::add(const dense_scan::DenseScanFrame& frame,
                                const dense_scan::FrameSignals& signals) {
  frames_.push_back(measure_picture(frame, signals, held_.measure(frame)));
  flashes_.add(frame);
}

PictureHealthResult PictureHealthAnalyzer::finish(const dense_scan::DenseScanResult& scan) {
  PictureHealthResult result = std::move(result_);
  result.status = scan.status;
  result.scan_error = scan.error;
  result.frames_decoded = scan.frames_decoded;
  const std::vector<std::optional<FrameInterval>> intervals =
      frame_intervals(scan.frame_pts_us, scan.nominal_frame_duration_us);
  result.frames_timed = static_cast<std::size_t>(
      std::count_if(intervals.begin(), intervals.end(),
                    [](const std::optional<FrameInterval>& interval) { return interval.has_value(); }));
  result.coverage = scan_range(intervals);

  double luma = 0.0;
  result.luma_min = 1.0;
  for (const PictureFrameMeasure& frame : frames_) {
    luma += frame.luma_mean;
    result.luma_min = std::min(result.luma_min, frame.luma_min);
    result.luma_max = std::max(result.luma_max, frame.luma_max);
  }
  result.luma_mean = luma / static_cast<double>(frames_.size());
  result.flash_transitions = flashes_.transitions().size();
  result.spans = find_picture_spans(frames_, intervals, flashes_.transitions());
  return result;
}

}  // namespace svp::vision::picture_health
