#include "scheduler_inbox.hpp"

#include "svp/progress/measurement_log.hpp"

#include <iterator>
#include <utility>

namespace svp::exec::detail {

void SchedulerInbox::lease_heartbeat(std::string_view lease_id) {
  push(HeartbeatEvent{.lease_id = std::string(lease_id)});
}

void SchedulerInbox::attempt_finished(std::string_view lease_id, AttemptOutput output) {
  const auto& task_id = output.result.task_id;
  const bool measure = svp::progress::measurement_enabled() &&
      task_id.starts_with("task.tracking.vstream_") && task_id.find(".window_") != std::string::npos;
  const auto wall_us = measure ? svp::progress::measurement_wall_us() : 0;
  const std::string task = measure ? task_id : std::string{};
  const auto attempt = output.result.attempt;
  push(FinishedEvent{.lease_id = std::string(lease_id), .output = std::move(output)});
  if (measure) {
    const nlohmann::json row{{"task", task}, {"lease", lease_id}, {"attempt", attempt},
                             {"wall_us", wall_us}};
    svp::progress::measurement_log("track_receipt", row.dump());
  }
}

void SchedulerInbox::attempt_failed(std::string_view lease_id, AttemptFailureKind kind,
                                    std::string message) {
  push(FailedEvent{
      .lease_id = std::string(lease_id), .kind = kind, .message = std::move(message)});
}

void SchedulerInbox::attempt_rejected(std::string_view lease_id, std::string code,
                                      std::string message) {
  push(RejectedEvent{
      .lease_id = std::string(lease_id), .code = std::move(code), .message = std::move(message)});
}

void SchedulerInbox::push(InboxEvent event) {
  const std::lock_guard lock(mutex_);
  events_.push_back(std::move(event));
  arrived_.notify_one();
}

std::vector<InboxEvent> SchedulerInbox::wait(std::chrono::milliseconds timeout) {
  std::unique_lock lock(mutex_);
  arrived_.wait_for(lock, timeout, [&] { return !events_.empty(); });
  std::vector<InboxEvent> drained(std::make_move_iterator(events_.begin()),
                                  std::make_move_iterator(events_.end()));
  events_.clear();
  return drained;
}

}  // namespace svp::exec::detail
