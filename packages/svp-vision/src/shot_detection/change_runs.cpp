#include "svp/vision/shot_detection/change_runs.hpp"

#include <algorithm>

namespace svp::vision::shot_detection {

ChangeRuns::ChangeRuns(const ScanHistory& history, const SourceFrameCounts& counts)
    : history_(history), counts_(counts) {}

void ChangeRuns::frame_added() {
  const std::size_t frame = history_.size() - 1;
  const bool changing = frame > 0 && history_.content(frame) >= kRunMinContent &&
                        !history_.dark(frame) && !history_.dark(frame - 1);
  if (changing) {
    if (open_) {
      open_->last = frame;
    } else {
      open_ = Run{frame, frame};
    }
  } else {
    close_open_run();
  }
  // A run is read once the frames after it that make its surroundings exist.
  std::vector<Run> still_waiting;
  for (const Run& run : waiting_) {
    if (run.last + counts_.adaptive_window <= frame) {
      evaluate(run);
    } else {
      still_waiting.push_back(run);
    }
  }
  waiting_ = std::move(still_waiting);
}

void ChangeRuns::finish() {
  close_open_run();
  for (const Run& run : waiting_) evaluate(run);
  waiting_.clear();
}

void ChangeRuns::close_open_run() {
  if (!open_) return;
  // Longer change is motion or a gradual transition (blend_windows.hpp).
  if (open_->last - open_->first + 1 <= counts_.max_run) waiting_.push_back(*open_);
  open_.reset();
}

void ChangeRuns::evaluate(const Run& run) {
  const std::size_t frames = history_.size();
  const std::size_t window = counts_.adaptive_window;

  double around = 0.0;
  std::size_t around_frames = 0;
  const std::size_t before = run.first > window ? run.first - window : 1;
  for (std::size_t frame = std::max<std::size_t>(before, 1); frame < run.first; ++frame) {
    around += history_.content(frame);
    ++around_frames;
  }
  for (std::size_t frame = run.last + 1; frame <= run.last + window && frame < frames; ++frame) {
    around += history_.content(frame);
    ++around_frames;
  }
  double within = 0.0;
  std::size_t peak = run.first;
  for (std::size_t frame = run.first; frame <= run.last; ++frame) {
    within += history_.content(frame);
    if (history_.content(frame) > history_.content(peak)) peak = frame;
  }
  const double run_mean = within / static_cast<double>(run.last - run.first + 1);
  const double around_mean = around_frames == 0 ? 0.0 : around / around_frames;
  // Surroundings that did not change at all make any run stand out.
  const bool stands_out = around_mean == 0.0 || run_mean >= kAdaptiveRatio * around_mean;
  if (!stands_out) return;

  const KeptFrame& outgoing = history_.kept(run.first - 1);
  const KeptFrame& incoming = history_.kept(run.last);
  const double change = content_between(outgoing, incoming);
  if (change < kCutContent && histogram_correlation(outgoing, incoming) > kCutHistogramCorrelation) {
    return;
  }

  double others = 0.0;
  for (std::size_t frame = run.first; frame <= run.last; ++frame) {
    if (frame != peak) others = std::max(others, history_.content(frame));
  }
  if (run.first == run.last || history_.content(peak) >= kAdaptiveRatio * others) {
    transitions_.push_back({.first = peak,
                            .last = peak,
                            .boundary = peak,
                            .out = CutType::hard_cut,
                            .in = CutType::hard_cut,
                            .change = history_.content(peak)});
    return;
  }

  const std::size_t middle = (run.first - 1 + run.last) / 2;
  const BlendFit fit = blend_fit(outgoing, history_.kept(middle), incoming);
  const bool blended = fit.residual <= kBlendMaxResidual && fit.share >= kBlendMinMiddleShare &&
                       fit.share <= kBlendMaxMiddleShare;
  const CutType type = blended ? CutType::cross_dissolve : CutType::unknown_transition;
  transitions_.push_back({.first = run.first,
                          .last = run.last,
                          .boundary = blended ? blend_boundary(history_, run.first - 1, run.last)
                                              : peak,
                          .out = type,
                          .in = type,
                          .change = change});
}

}  // namespace svp::vision::shot_detection
