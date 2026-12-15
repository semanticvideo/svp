#include "calibration_progress.hpp"

#include "build_ended_message.hpp"

#include <utility>

namespace svp::builder::workers {

WorkerCalibrationProgress::WorkerCalibrationProgress(BuildProgressSink& sink,
                                                     std::size_t workers, Hooks hooks)
    : sink_(sink), hooks_(std::move(hooks)), begun_(workers, false), ended_(workers, false) {
  if (!hooks_.cancelled) {
    hooks_.cancelled = [] { return false; };
  }
}

void WorkerCalibrationProgress::begin(std::size_t worker) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (closed_ || no_more_workers_ || worker >= begun_.size() || begun_[worker]) {
    return;
  }
  if (!started_) {
    started_ = true;
    emit_locked(make_stage_started(ProgressStageId::worker_calibration));
  }
  begun_[worker] = true;
  ++begun_count_;
  emit_progress_locked();
}

void WorkerCalibrationProgress::end(std::size_t worker, bool ready) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!open_locked() || worker >= begun_.size() || !begun_[worker] || ended_[worker]) {
    return;
  }
  ended_[worker] = true;
  ++ended_count_;
  if (ready) {
    ++ready_count_;
  }
  emit_progress_locked();
  close_if_done_locked();
}

void WorkerCalibrationProgress::no_more_workers() {
  const std::lock_guard<std::mutex> lock(mutex_);
  no_more_workers_ = true;
  if (open_locked()) {
    close_if_done_locked();
  }
}

void WorkerCalibrationProgress::abandon(const std::string& why) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!open_locked()) {
    closed_ = true;
    return;
  }
  close_locked(make_stage_failed(ProgressStageId::worker_calibration, why));
}

void WorkerCalibrationProgress::close_if_done_locked() {
  // If every candidate has already begun, no replacement can start.
  // Report calibration itself even while their source copies are in flight.
  if ((!no_more_workers_ && begun_count_ < begun_.size()) || ended_count_ < begun_count_) {
    return;
  }
  const std::string summary = std::to_string(ready_count_) + " of " +
                              std::to_string(begun_count_) + " worker(s) ready";
  bool cancelled = false;
  try {
    cancelled = hooks_.cancelled();
  } catch (...) {
  }
  if (cancelled) {
    close_locked(make_stage_failed(ProgressStageId::worker_calibration,
                                   std::string(kBuildEndedBeforeReady) + "; " + summary));
  } else if (ready_count_ == 0) {
    close_locked(make_stage_failed(ProgressStageId::worker_calibration, summary));
  } else {
    close_locked(make_stage_completed(ProgressStageId::worker_calibration, summary));
  }
}

void WorkerCalibrationProgress::emit_locked(const ProgressEvent& event) {
  try {
    sink_.emit(event);
  } catch (...) {
    // Progress is never a reason for a worker, or the build, to fail.
  }
}

void WorkerCalibrationProgress::emit_progress_locked() {
  emit_locked(make_stage_progress(ProgressStageId::worker_calibration, ended_count_,
                                  begun_count_, "workers"));
}

void WorkerCalibrationProgress::close_locked(const ProgressEvent& last) {
  closed_ = true;
  emit_locked(last);
}

CalibrationEndedOnExit::~CalibrationEndedOnExit() {
  if (progress_ == nullptr) {
    return;
  }
  try {
    progress_->end(worker_, false);
  } catch (...) {
  }
}

}  // namespace svp::builder::workers
