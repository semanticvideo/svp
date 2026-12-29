#include "svp/vision/shot_detection/change_runs.hpp"

#include <algorithm>

namespace svp::vision::shot_detection {

ChangeRuns::ChangeRuns(const ScanHistory& history, const SourceFrameCounts& counts)
    : history_(history), counts_(counts) {}

void ChangeRuns::frame_added() {
  const std::size_t frame = history_.size() - 1;
  // A change into or out of black is a dark transition's (dark_transitions.hpp).
  const bool changing = frame > 0 && history_.content(frame) >= kRunMinContent &&
                        history_.dark(frame) == history_.dark(frame - 1);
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
  const auto read_ready = [&](std::vector<Run>& runs, void (ChangeRuns::*read)(const Run&)) {
    std::vector<Run> still_waiting;
    for (const Run& run : runs) {
      if (run.last + counts_.adaptive_window <= frame) {
        (this->*read)(run);
      } else {
        still_waiting.push_back(run);
      }
    }
    runs = std::move(still_waiting);
  };
  read_ready(waiting_, &ChangeRuns::evaluate);
  read_ready(long_waiting_, &ChangeRuns::evaluate_long);
}

void ChangeRuns::finish() {
  close_open_run();
  for (const Run& run : waiting_) evaluate(run);
  for (const Run& run : long_waiting_) evaluate_long(run);
  waiting_.clear();
  long_waiting_.clear();
}

void ChangeRuns::close_open_run() {
  if (!open_) return;
  // Longer change is motion or a gradual transition (blend_windows.hpp).
  if (open_->last - open_->first + 1 <= counts_.max_run) {
    waiting_.push_back(*open_);
  } else {
    long_waiting_.push_back(*open_);
  }
  open_.reset();
}

double ChangeRuns::surroundings(std::size_t first, std::size_t last) const {
  const std::size_t frames = history_.size();
  const std::size_t window = counts_.adaptive_window;
  double around = 0.0;
  std::size_t around_frames = 0;
  const std::size_t before = first > window ? first - window : 1;
  for (std::size_t frame = std::max<std::size_t>(before, 1); frame < first; ++frame) {
    around += history_.content(frame);
    ++around_frames;
  }
  for (std::size_t frame = last + 1; frame <= last + window && frame < frames; ++frame) {
    around += history_.content(frame);
    ++around_frames;
  }
  return around_frames == 0 ? 0.0 : around / static_cast<double>(around_frames);
}

void ChangeRuns::evaluate_long(const Run& run) {
  // Each frame against the frames beside it, inside the run or not; its own
  // change compares the frame with the one before, so it is a cut's change.
  for (std::size_t frame = run.first; frame <= run.last; ++frame) {
    const double change = history_.content(frame);
    const double around = surroundings(frame, frame);
    const bool stands_out = around == 0.0 || change >= kAdaptiveRatio * around;
    const bool differs = change >= kCutContent ||
                         history_.histogram_correlation(frame) <= kCutHistogramCorrelation;
    if (!stands_out || !differs) continue;
    transitions_.push_back({.first = frame,
                            .last = frame,
                            .boundary = frame,
                            .out = CutType::hard_cut,
                            .in = CutType::hard_cut,
                            .change = change});
  }
}

void ChangeRuns::evaluate(const Run& run) {
  double within = 0.0;
  std::size_t peak = run.first;
  for (std::size_t frame = run.first; frame <= run.last; ++frame) {
    within += history_.content(frame);
    if (history_.content(frame) > history_.content(peak)) peak = frame;
  }
  const double run_mean = within / static_cast<double>(run.last - run.first + 1);
  const double around_mean = surroundings(run.first, run.last);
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
