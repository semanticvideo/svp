#include "progress_stage_scope.hpp"

#include <utility>

namespace svp::builder {

ProgressStageScope::ProgressStageScope(BuildProgressSink* sink, ProgressStageId stage,
                                       std::function<bool()> cancelled)
    : sink_(sink), stage_(stage), cancelled_(std::move(cancelled)) {}

ProgressStageScope::~ProgressStageScope() {
  try {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (opened_ && !closed_) {
      close_locked(make_stage_failed(
          stage_, cancelled_locked() ? "cancelled" : "stopped before it completed"));
    }
  } catch (...) {
  }
}

void ProgressStageScope::open(const std::string& message) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (opened_ || closed_) {
    return;
  }
  opened_ = true;
  emit_locked(make_stage_started(stage_, message));
}

void ProgressStageScope::progress(std::uint64_t current, std::uint64_t total,
                                  const std::string& unit) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!opened_ || closed_) {
    return;
  }
  emit_locked(make_stage_progress(stage_, current, total, unit));
}

void ProgressStageScope::complete(const std::string& message) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!opened_ || closed_) {
    return;
  }
  if (cancelled_locked()) {
    close_locked(make_stage_failed(stage_, message.empty() ? "cancelled" : "cancelled; " + message));
  } else {
    close_locked(make_stage_completed(stage_, message));
  }
}

void ProgressStageScope::fail(const std::string& why) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (!opened_ || closed_) {
    return;
  }
  close_locked(make_stage_failed(stage_, why));
}

bool ProgressStageScope::is_open() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return opened_ && !closed_;
}

void ProgressStageScope::emit_locked(const ProgressEvent& event) {
  if (sink_ == nullptr) {
    return;
  }
  try {
    sink_->emit(event);
  } catch (...) {
    // Progress is never a reason for the work it reports, or the build, to
    // fail.
  }
}

void ProgressStageScope::close_locked(const ProgressEvent& last) {
  closed_ = true;
  emit_locked(last);
}

bool ProgressStageScope::cancelled_locked() {
  if (!cancelled_) {
    return false;
  }
  try {
    return cancelled_();
  } catch (...) {
    return false;
  }
}

}  // namespace svp::builder
