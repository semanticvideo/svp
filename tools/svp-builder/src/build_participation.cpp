#include "svp/builder/build_participation.hpp"

#include <algorithm>
#include <chrono>
#include <utility>

namespace svp::builder {
namespace {

std::int64_t steady_now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace

std::string_view mac_outcome_name(MacOutcome outcome) noexcept {
  switch (outcome) {
    case MacOutcome::used:
      return "used";
    case MacOutcome::not_ready:
      return "not_ready";
    case MacOutcome::cut_off:
      return "cut_off";
    case MacOutcome::over_cap:
      return "over_cap";
  }
  return "not_ready";
}

BuildParticipation::BuildParticipation(NowMs now_ms)
    : now_ms_(now_ms ? std::move(now_ms) : NowMs(steady_now_ms)) {
  this_mac_.this_mac = true;
  this_mac_.outcome = MacOutcome::used;
}

MacParticipation& BuildParticipation::worker_locked(std::string_view pairing_id) {
  const auto found =
      std::find_if(workers_.begin(), workers_.end(),
                   [pairing_id](const MacParticipation& mac) { return mac.pairing_id == pairing_id; });
  if (found != workers_.end()) {
    return *found;
  }
  MacParticipation& added = workers_.emplace_back();
  added.pairing_id = std::string(pairing_id);
  added.outcome = MacOutcome::not_ready;
  return added;
}

void BuildParticipation::consider_worker(std::string_view pairing_id) {
  const std::lock_guard<std::mutex> lock(mutex_);
  (void)worker_locked(pairing_id);
}

void BuildParticipation::worker_reached(std::string_view pairing_id, std::string address) {
  const std::lock_guard<std::mutex> lock(mutex_);
  worker_locked(pairing_id).address = std::move(address);
}

void BuildParticipation::worker_supplied(std::string_view pairing_id,
                                         const WorkerTransfer& transfer) {
  const std::lock_guard<std::mutex> lock(mutex_);
  WorkerTransfer& total = worker_locked(pairing_id).transfer;
  total.bytes_received += transfer.bytes_received;
  total.bytes_relayed += transfer.bytes_relayed;
  total.runtime_pushed = total.runtime_pushed || transfer.runtime_pushed;
  for (const std::string& bundle : transfer.model_bundles_pushed) {
    if (std::find(total.model_bundles_pushed.begin(), total.model_bundles_pushed.end(), bundle) ==
        total.model_bundles_pushed.end()) {
      total.model_bundles_pushed.push_back(bundle);
    }
  }
}

void BuildParticipation::worker_outcome(std::string_view pairing_id, MacOutcome outcome,
                                        std::string detail) {
  const std::lock_guard<std::mutex> lock(mutex_);
  MacParticipation& worker = worker_locked(pairing_id);
  worker.outcome = outcome;
  worker.outcome_detail = std::move(detail);
}

void BuildParticipation::worker_executor(std::string_view executor_id,
                                         std::string_view pairing_id) {
  const std::lock_guard<std::mutex> lock(mutex_);
  (void)worker_locked(pairing_id);
  executor_pairing_.insert_or_assign(std::string(executor_id), std::string(pairing_id));
}

BuildParticipation::SchedulerId BuildParticipation::new_scheduler() {
  const std::lock_guard<std::mutex> lock(mutex_);
  return next_scheduler_++;
}

void BuildParticipation::scheduler_executor(SchedulerId scheduler, std::string_view executor_id) {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (const auto pairing = executor_pairing_.find(executor_id); pairing != executor_pairing_.end()) {
    scheduler_executors_[pairing->second].try_emplace(ScopedId{scheduler, executor_id});
  }
}

void BuildParticipation::observe(SchedulerId scheduler, const svp::exec::AttemptEvent& event,
                                 std::string_view task_type) {
  using Kind = svp::exec::AttemptEventKind;
  const std::lock_guard<std::mutex> lock(mutex_);
  const std::int64_t now = now_ms_();
  const auto pairing = executor_pairing_.find(event.executor_id);
  MacParticipation& mac = pairing == executor_pairing_.end() ? this_mac_
                                                             : worker_locked(pairing->second);
  if (event.kind == Kind::leased) {
    open_leases_.insert_or_assign(ScopedId{scheduler, event.lease_id},
                                  OpenLease{.executor_id = event.executor_id, .leased_at_ms = now});
    return;
  }
  if (event.kind == Kind::executor_quarantined) {
    // Its other leases are abandoned with no event of their own: they end now.
    for (auto lease = open_leases_.begin(); lease != open_leases_.end();) {
      if (lease->first.first == scheduler && lease->second.executor_id == event.executor_id) {
        mac.busy_ms += now - lease->second.leased_at_ms;
        lease = open_leases_.erase(lease);
      } else {
        ++lease;
      }
    }
    if (!mac.this_mac) {
      scheduler_executors_[mac.pairing_id][ScopedId{scheduler, event.executor_id}] = event.detail;
    }
    return;
  }
  // Every other kind ends its attempt's lease.
  if (const auto lease = open_leases_.find(ScopedId{scheduler, event.lease_id}); lease != open_leases_.end()) {
    mac.busy_ms += now - lease->second.leased_at_ms;
    open_leases_.erase(lease);
  }
  switch (event.kind) {
    case Kind::committed:
      ++mac.tasks_committed;
      ++mac.tasks_by_type[std::string(task_type)];
      break;
    case Kind::failed:
    case Kind::expired:
    case Kind::deadline_exceeded:
      ++mac.failed_attempts;
      break;
    case Kind::rejected:
      ++mac.declined_leases;
      break;
    default:
      break;
  }
}

std::vector<MacParticipation> BuildParticipation::macs() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  std::vector<MacParticipation> macs{this_mac_};
  macs.insert(macs.end(), workers_.begin(), workers_.end());
  const std::int64_t now = now_ms_();
  for (const auto& [key, lease] : open_leases_) {
    const auto pairing = executor_pairing_.find(lease.executor_id);
    auto mac = macs.begin();
    if (pairing != executor_pairing_.end()) {
      mac = std::find_if(macs.begin() + 1, macs.end(), [&pairing](const MacParticipation& worker) {
        return worker.pairing_id == pairing->second;
      });
    }
    mac->busy_ms += now - lease.leased_at_ms;
  }
  for (MacParticipation& mac : macs) {
    const auto executors = scheduler_executors_.find(mac.pairing_id);
    if (mac.outcome == MacOutcome::used && executors != scheduler_executors_.end() &&
        !executors->second.empty() &&
        std::all_of(executors->second.begin(), executors->second.end(),
                    [](const auto& entry) { return entry.second.has_value(); })) {
      mac.outcome = MacOutcome::cut_off;
      mac.outcome_detail = *executors->second.rbegin()->second;
    }
  }
  return macs;
}

}  // namespace svp::builder
