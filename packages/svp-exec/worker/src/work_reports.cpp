#include "svp/exec/worker/work_reports.hpp"

#include "svp/exec/worker/transfer_messages.hpp"

namespace svp::exec::worker {

WorkReports::WorkReports(FrameWriter& writer, std::chrono::milliseconds interval)
    : writer_(writer), interval_(interval), reporter_([this] { report(); }) {}

WorkReports::~WorkReports() {
  {
    const std::lock_guard lock(mutex_);
    stop_ = true;
  }
  changed_.notify_all();
  reporter_.join();
}

void WorkReports::report() {
  std::unique_lock lock(mutex_);
  while (!stop_) {
    if (!working_) {
      changed_.wait(lock);
      continue;
    }
    const std::uint64_t scope = scope_;
    if (changed_.wait_for(lock, interval_,
                          [&] { return stop_ || !working_ || scope_ != scope; })) {
      continue;
    }
    // Written under the lock, so a Scope that ends waits for it and no
    // report follows the work's answer.
    try {
      writer_.write(make_working_frame());
    } catch (...) {
      // The coordinator is gone; the session finds out on its own.
      stop_ = true;
    }
  }
}

WorkReports::Scope::Scope(WorkReports* reports) : reports_(reports) {
  if (reports_ == nullptr) {
    return;
  }
  {
    const std::lock_guard lock(reports_->mutex_);
    reports_->working_ = true;
    ++reports_->scope_;
  }
  reports_->changed_.notify_all();
}

WorkReports::Scope::~Scope() {
  if (reports_ == nullptr) {
    return;
  }
  {
    const std::lock_guard lock(reports_->mutex_);
    reports_->working_ = false;
  }
  reports_->changed_.notify_all();
}

}  // namespace svp::exec::worker
