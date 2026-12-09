#include "progress_stage_scope.hpp"

namespace svp::builder {

ProgressStageScope::ProgressStageScope(BuildProgressSink* sink, ProgressStageId stage,
                                       const svp::exec::CancellationToken* cancellation)
    : sink_(sink), stage_(stage), cancellation_(cancellation) {}

ProgressStageScope::~ProgressStageScope() {
  try {
    if (opened_ && !closed_) {
      close(make_stage_failed(
          stage_, cancelled() ? "cancelled" : "stopped before it completed"));
    }
  } catch (...) {
  }
}

void ProgressStageScope::open(const std::string& message) {
  if (opened_ || closed_) {
    return;
  }
  opened_ = true;
  emit(make_stage_started(stage_, message));
}

void ProgressStageScope::progress(std::uint64_t current, std::uint64_t total,
                                  const std::string& unit) {
  if (!opened_ || closed_) {
    return;
  }
  emit(make_stage_progress(stage_, current, total, unit));
}

void ProgressStageScope::complete(const std::string& message) {
  if (!opened_ || closed_) {
    return;
  }
  if (cancelled()) {
    close(make_stage_failed(stage_, message.empty() ? "cancelled" : "cancelled; " + message));
  } else {
    close(make_stage_completed(stage_, message));
  }
}

void ProgressStageScope::fail(const std::string& why) {
  if (!opened_ || closed_) {
    return;
  }
  close(make_stage_failed(stage_, why));
}

bool ProgressStageScope::is_open() const {
  return opened_ && !closed_;
}

void ProgressStageScope::emit(const ProgressEvent& event) {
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

void ProgressStageScope::close(const ProgressEvent& last) {
  closed_ = true;
  emit(last);
}

bool ProgressStageScope::cancelled() const noexcept {
  return cancellation_ != nullptr && cancellation_->requested();
}

}  // namespace svp::builder
