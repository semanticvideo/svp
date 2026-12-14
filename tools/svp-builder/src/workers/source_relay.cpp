#include "supply_measure.hpp"
#include "source_relay.hpp"

#include <algorithm>
#include <utility>

namespace svp::builder::workers {

using svp::exec::worker::BlobRef;
using svp::exec::worker::RelayAccept;
using svp::exec::worker::RelayAcceptAnswer;
using svp::exec::worker::RelayForwardAnswer;
using svp::exec::worker::RelayForwardRequest;
using svp::exec::worker::RelayWaitReport;
using svp::exec::worker::WorkerHelloAck;
using svp::exec::worker::WorkerSessionClient;

SourceRelay::SourceRelay(std::size_t members, std::vector<BlobRef> blobs,
                         std::function<void(const std::string&)> log)
    : blobs_(std::move(blobs)), log_(std::move(log)), members_(members) {}

void SourceRelay::reach_locked(std::size_t member, Phase phase) {
  Member& self = members_[member];
  const auto next = static_cast<Phase>(static_cast<int>(phase) + 1);
  if (static_cast<int>(self.reached) < static_cast<int>(next)) {
    self.reached = next;
  }
  changed_.notify_all();
}

void SourceRelay::wait_all_past(std::unique_lock<std::mutex>& lock, Phase phase) {
  changed_.wait(lock, [&] {
    return std::all_of(members_.begin(), members_.end(), [&](const Member& member) {
      return member.left || static_cast<int>(member.reached) > static_cast<int>(phase);
    });
  });
}

void SourceRelay::plan_locked() {
  planned_ = true;
  for (std::size_t index = 0; index < members_.size(); ++index) {
    if (!members_[index].left && members_[index].eligible) {
      Hop hop;
      hop.member = index;
      // The first worker is sent the blobs by this Mac and holds no ticket.
      if (!chain_.empty()) {
        hop.ticket = svp::exec::worker::make_relay_ticket();
      }
      chain_.push_back(std::move(hop));
    }
  }
  if (chain_.size() < 2) {
    chain_.clear();
    return;
  }
  for (std::size_t position = 0; position < chain_.size(); ++position) {
    members_[chain_[position].member].position = position;
  }
  if (log_) {
    log_("source relay: " + std::to_string(chain_.size()) +
         " workers pass the source along a chain; this Mac sends it once");
  }
}

void SourceRelay::leave(std::size_t member) {
  const std::lock_guard lock(mutex_);
  if (member >= members_.size() || members_[member].left) {
    return;
  }
  members_[member].left = true;
  changed_.notify_all();
}

RelayPart SourceRelay::take_part(std::size_t member, WorkerSessionClient& client,
                                 const WorkerHelloAck& ack,
                                 const std::function<void(std::uint64_t)>& progress) {
  if (member >= members_.size()) {
    return {};
  }
  // Leaves however the session fails, so no phase waits for this member.
  struct LeaveOnThrow {
    SourceRelay& relay;
    std::size_t member;
    bool armed = true;
    ~LeaveOnThrow() {
      if (armed) {
        relay.leave(member);
      }
    }
  } leave_on_throw{*this, member};

  const bool speaks_relay = svp::exec::worker::worker_accepts_source_relay(ack.protocol);
  const bool lacks_all = !blobs_.empty() && speaks_relay && client.missing_blobs(blobs_) == blobs_;

  std::unique_lock lock(mutex_);
  if (members_[member].left) {
    leave_on_throw.armed = false;
    return {};
  }
  members_[member].eligible = lacks_all;
  reach_locked(member, Phase::arriving);
  wait_all_past(lock, Phase::arriving);
  if (!planned_) {
    plan_locked();
  }
  const std::optional<std::size_t> found = members_[member].position;
  if (!found) {
    reach_locked(member, Phase::receiving);
    leave_on_throw.armed = false;
    return {};
  }
  const std::size_t position = *found;

  // 2. Every worker after the first accepts its own ticket.
  if (position > 0) {
    const RelayAccept accept{.ticket = chain_[position].ticket, .blobs = blobs_};
    lock.unlock();
    const RelayAcceptAnswer answer = client.relay_accept(accept);
    lock.lock();
    if (answer.accepted) {
      chain_[position].accepted = answer.endpoint;
    } else {
      chain_[position].accept_problem = answer.reason;
    }
  }
  reach_locked(member, Phase::accepting);
  wait_all_past(lock, Phase::accepting);

  // 3. Every worker whose next one accepted connects to it.
  if (position + 1 < chain_.size() && chain_[position + 1].accepted) {
    const RelayForwardRequest forward{.ticket = chain_[position + 1].ticket,
                                      .blobs = blobs_,
                                      .to = *chain_[position + 1].accepted};
    lock.unlock();
    const RelayForwardAnswer answer = client.relay_forward(forward);
    lock.lock();
    chain_[position + 1].connected = answer.connected;
    chain_[position + 1].connect_problem = answer.reason;
  } else if (position + 1 < chain_.size() && chain_[position + 1].accept_problem.empty()) {
    chain_[position + 1].connect_problem = "the next worker did not answer its ticket";
  }
  reach_locked(member, Phase::forwarding);
  wait_all_past(lock, Phase::forwarding);

  // 4. Fed by the previous worker: wait for the relay. Otherwise this Mac
  // sends the blobs (the caller's send_blobs), which this worker passes on.
  RelayPart part;
  const Hop& hop = chain_[position];
  if (position > 0 && !hop.connected) {
    part.note = "not relayed (" +
                (hop.accept_problem.empty() ? hop.connect_problem : hop.accept_problem) +
                "); sent directly";
  }
  const bool fed = position > 0 && hop.connected;
  reach_locked(member, Phase::receiving);
  lock.unlock();
  supply_event("receiving", ack.worker_id, position);
  if (fed) {
    const RelayWaitReport report = client.relay_wait(progress);
    if (report.complete) {
      for (const BlobRef& blob : blobs_) {
        part.bytes_relayed += blob.bytes;
      }
    }
    if (!report.reason.empty()) {
      part.note = report.complete ? "relay: " + report.reason
                                  : "relay ended (" + report.reason + "); sent directly";
    }
  }
  leave_on_throw.armed = false;
  return part;
}

SourceRelaySeat::~SourceRelaySeat() {
  if (relay_ != nullptr) {
    relay_->leave(member_);
  }
}

RelayPart SourceRelaySeat::take_part(WorkerSessionClient& client, const WorkerHelloAck& ack) {
  if (relay_ == nullptr) {
    return {};
  }
  return relay_->take_part(member_, client, ack, progress_);
}

}  // namespace svp::builder::workers
