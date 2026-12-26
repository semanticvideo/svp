#include "svp/vision/shot_detection/dark_transitions.hpp"

namespace svp::vision::shot_detection {

DarkTransitions::DarkTransitions(const ScanHistory& history, const SourceFrameCounts& counts)
    : history_(history),
      counts_(counts),
      longest_fade_(counts.longest_fade) {}

void DarkTransitions::frame_added() {
  const std::size_t frame = history_.size() - 1;
  const bool dark = history_.dark(frame);

  // Brightening after a dark run goes on while each frame is brighter than
  // the one before.
  if (run_ && !in_run_) {
    const bool brighter = !dark && history_.intensity(fade_in_last_ + 1) < history_.intensity(frame);
    if (brighter && fade_in_last_ - run_->last < longest_fade_) {
      ++fade_in_last_;
    } else {
      end_brightening();
    }
  }

  if (dark) {
    if (in_run_) {
      run_->last = frame;
    } else {
      start_run(frame);
    }
    return;
  }
  if (in_run_) {
    in_run_ = false;
    fade_in_last_ = run_->last;
  }
}

void DarkTransitions::finish() {
  // A dark run still open is the tail of the source.
  if (run_ && !in_run_) end_brightening();
  if (run_ && in_run_) {
    const DarkRun& run = *run_;
    if (long_run(run)) {
      if (!run.at_head) transitions_.push_back(entry(run));
    } else {
      short_runs_.push_back({.first = run.first,
                             .last = run.last,
                             .entry = run.at_head ? std::nullopt : std::optional(entry(run))});
    }
  }
  run_.reset();
  in_run_ = false;
}

bool DarkTransitions::long_run(const DarkRun& run) const {
  return run.last - run.first + 1 > counts_.max_black_transition;
}

Transition DarkTransitions::entry(const DarkRun& run) const {
  return {.first = run.fade_out_first,
          .last = run.first,
          .boundary = run.first,
          .out = run.out,
          .in = run.out,
          .change = content_between(run.before, run.first_dark)};
}

void DarkTransitions::start_run(std::size_t first) {
  if (first == 0) {
    run_ = DarkRun{.first = 0, .last = 0, .at_head = true, .fade_out_first = 0};
    in_run_ = true;
    return;
  }
  // Walk back over the frames that darkened steadily into the run.
  std::size_t fade_first = first;
  while (fade_first - 1 > 0 &&
         history_.intensity(fade_first - 1) < history_.intensity(fade_first - 2) &&
         first - fade_first < longest_fade_) {
    --fade_first;
  }
  const bool fade = first - fade_first >= counts_.fade_min &&
                    history_.intensity(first - 1) <= kFadeFloor * history_.intensity(fade_first);
  if (!fade) fade_first = first;
  run_ = DarkRun{.first = first,
                 .last = first,
                 .fade_out_first = fade_first,
                 .out = fade ? CutType::fade : CutType::black,
                 .before = history_.kept(fade_first - 1),
                 .first_dark = history_.kept(first)};
  in_run_ = true;
}

void DarkTransitions::end_brightening() {
  const DarkRun& run = *run_;
  std::size_t fade_last = fade_in_last_;
  const bool fade = fade_last - run.last >= counts_.fade_min &&
                    history_.intensity(run.last + 1) <= kFadeFloor * history_.intensity(fade_last);
  if (!fade) fade_last = run.last;
  const CutType in = fade ? CutType::fade : CutType::black;
  const KeptFrame& after = history_.kept(fade_last + 1);
  const Transition exit{.first = run.last,
                        .last = fade_last,
                        .boundary = run.last + 1,
                        .out = in,
                        .in = in,
                        .change = content_between(history_.kept(run.last), after)};
  if (long_run(run)) {
    if (!run.at_head) transitions_.push_back(entry(run));
    transitions_.push_back(exit);
  } else if (run.at_head) {
    short_runs_.push_back({.first = run.first, .last = run.last, .exit = exit});
  } else {
    short_runs_.push_back({.first = run.first,
                           .last = run.last,
                           .entry = entry(run),
                           .exit = exit,
                           .through = Transition{.first = run.fade_out_first,
                                                 .last = fade_last,
                                                 .boundary = (run.first + run.last + 1) / 2,
                                                 .out = run.out,
                                                 .in = in,
                                                 .change = content_between(run.before, after)}});
  }
  run_.reset();
}

}  // namespace svp::vision::shot_detection
