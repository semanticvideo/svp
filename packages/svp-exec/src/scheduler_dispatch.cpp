#include "scheduler_run.hpp"

#include "svp/exec/lease_policy.hpp"
#include "svp/progress/measurement_log.hpp"

#include <algorithm>
#include <cstdio>

namespace svp::exec::detail {

void SchedulerRun::dispatch(std::chrono::milliseconds now) {
  while (!ready_queue_.empty()) {
    std::optional<std::size_t> selected_executor;
    std::optional<std::size_t> selected_task;
    // Prefer a usable executor with fewer active jobs. Keep the existing
    // executor order for ties and the existing task order on each executor.
    for (std::size_t executor = 0; executor < executors_.size(); ++executor) {
      const ExecutorRecord& record = executors_[executor];
      if (record.quarantined || record.active >= record.executor->slots() ||
          backing_off(executor, now) ||
          (selected_executor && record.active >= executors_[*selected_executor].active)) {
        continue;
      }
      if (const auto task = pick_task(executor)) {
        selected_executor = executor;
        selected_task = task;
        if (record.active == 0) {
          break;
        }
      }
    }
    if (!selected_executor) {
      break;
    }
    grant(*selected_task, *selected_executor, false);
  }
  if (policy_.speculative_duplicates && ready_queue_.empty()) {
    dispatch_speculative(now);
  }
}

// First ready task in queue order this executor should take. With
// prefer_different_executor, a task this executor already failed is left for
// another usable executor, and taken only when none exists.
std::optional<std::size_t> SchedulerRun::pick_task(std::size_t executor) const {
  const Executor& candidate = *executors_[executor].executor;
  for (const std::size_t task : ready_queue_) {
    if (!candidate.accepts(graph_.node(task).spec)) {
      continue;
    }
    if (!policy_.retry.prefer_different_executor || !tasks_[task].avoid.contains(executor) ||
        !has_other_usable_executor(task, executor)) {
      return task;
    }
  }
  return std::nullopt;
}

bool SchedulerRun::has_other_usable_executor(std::size_t task, std::size_t executor) const {
  for (std::size_t other = 0; other < executors_.size(); ++other) {
    if (other != executor && !executors_[other].quarantined &&
        !tasks_[task].avoid.contains(other) &&
        executors_[other].executor->accepts(graph_.node(task).spec)) {
      return true;
    }
  }
  return false;
}

// Plan §4.4 stragglers: an idle executor duplicates the longest-running
// lease of a task that has exactly one attempt in flight on another
// executor. The duplicate is its own attempt; whichever verified result
// arrives first commits and the other is compared against it.
void SchedulerRun::dispatch_speculative(std::chrono::milliseconds now) {
  for (std::size_t executor = 0; executor < executors_.size(); ++executor) {
    ExecutorRecord& record = executors_[executor];
    if (backing_off(executor, now)) {
      continue;
    }
    while (!record.quarantined && record.active < record.executor->slots()) {
      const LeaseRecord* oldest = nullptr;
      for (const auto& [lease_id, lease] : leases_) {
        const TaskRecord& task = tasks_[lease.task];
        if (lease.executor == executor || task.phase == TaskPhase::committed ||
            task.active_leases.size() != 1 || task.avoid.contains(executor) ||
            !record.executor->accepts(graph_.node(lease.task).spec)) {
          continue;
        }
        if (oldest == nullptr || lease.granted_at < oldest->granted_at) {
          oldest = &lease;
        }
      }
      if (oldest == nullptr) {
        break;
      }
      grant(oldest->task, executor, true);
    }
  }
}

void SchedulerRun::grant(std::size_t task_index, std::size_t executor, bool speculative) {
  const TaskSpec& spec = graph_.node(task_index).spec;
  TaskRecord& task = tasks_[task_index];
  ExecutorRecord& record = executors_[executor];

  if (svp::progress::measurement_enabled() &&
      (spec.task_type == "track.window" || spec.task_type == "asr.chunk_batch") &&
      std::none_of(leases_.begin(), leases_.end(), [&](const auto& entry) {
        return graph_.node(entry.second.task).spec.task_type == spec.task_type;
      })) {
    nlohmann::json candidates = nlohmann::json::array();
    for (const ExecutorRecord& candidate : executors_) {
      if (candidate.executor->accepts(spec)) {
        candidates.push_back({{"id", candidate.executor->id()},
                              {"slots", candidate.executor->slots()},
                              {"active", candidate.active}});
      }
    }
    const nlohmann::json selection{{"session", spec.build_session_id}, {"type", spec.task_type},
                                   {"candidates_in_order", candidates}};
    svp::progress::measurement_log("candidates", selection.dump());
  }

  LeaseRecord lease;
  lease.task = task_index;
  lease.executor = executor;
  lease.speculative = speculative;
  lease.grant_sequence = next_lease_number_;
  const LeasePolicy& lease_policy = lease_policy_for(policy_, spec.task_type);
  lease.lease = Lease{.lease_id = "lease_" + std::to_string(next_lease_number_++),
                      .attempt = ++task.attempts_started,
                      .duration = lease_duration(lease_policy, spec.resources.est_seconds),
                      .heartbeat_interval = lease_policy.heartbeat_interval};
  lease.granted_at = clock_.now();
  lease.expires_at = lease.granted_at + lease.lease.duration;
  lease.deadline_at =
      lease.granted_at + attempt_deadline(lease_policy, spec.resources.est_seconds);

  task.phase = TaskPhase::leased;
  task.active_leases.insert(lease.lease.lease_id);
  ready_queue_.erase(task_index);
  ++record.active;
  ++outcome_.stats.attempts_started;
  if (speculative) {
    ++outcome_.stats.speculative_attempts;
  }
  const Lease issued = lease.lease;
  emit(AttemptEventKind::leased, lease);
  leases_.emplace(issued.lease_id, std::move(lease));
  record.executor->assign(spec, issued);
}

}  // namespace svp::exec::detail
