#include "svp/exec/worker/source_relays.hpp"

#include "svp/exec/remote/remote_error.hpp"
#include "svp/exec/remote/remote_executor.hpp"
#include "svp/exec/worker/local_addresses.hpp"
#include "svp/exec/worker/pairing_proof.hpp"
#include "svp/exec/worker/worker_error.hpp"

#include <thread>
#include <utility>

namespace svp::exec::worker {

RelayTicket::RelayTicket(remote::PairingKey key, std::vector<BlobRef> blobs)
    : key_(std::move(key)), blobs_(std::move(blobs)) {}

bool RelayTicket::set_forward(std::shared_ptr<RelayForward> forward) {
  const std::lock_guard lock(mutex_);
  if (forward_taken_ || ended_) {
    return false;
  }
  forward_ = std::move(forward);
  return true;
}

std::shared_ptr<RelayForward> RelayTicket::forward() const {
  const std::lock_guard lock(mutex_);
  return forward_;
}

std::shared_ptr<RelayForward> RelayTicket::take_forward() {
  const std::lock_guard lock(mutex_);
  forward_taken_ = true;
  return forward_;
}

std::shared_ptr<RelayForward> RelayTicket::take_forward_if_unclaimed() {
  std::shared_ptr<RelayForward> forward;
  {
    const std::lock_guard lock(mutex_);
    if (claimed_) {
      return nullptr;
    }
    claimed_ = true;
    forward_taken_ = true;
    forward = std::move(forward_);
    if (!ended_) {
      ended_ = true;
      complete_ = false;
      reason_ = "the coordinator sent this worker the blobs itself";
    }
  }
  changed_.notify_all();
  return forward;
}

void RelayTicket::release_connection() {
  const std::lock_guard lock(mutex_);
  close_connection_ = nullptr;
}

void RelayTicket::received(std::uint64_t bytes) {
  const std::lock_guard lock(mutex_);
  received_ += bytes;
}

void RelayTicket::end(bool complete, std::string reason) {
  {
    const std::lock_guard lock(mutex_);
    if (ended_) {
      return;
    }
    ended_ = true;
    complete_ = complete;
    reason_ = std::move(reason);
  }
  changed_.notify_all();
}

RelayWaitReport RelayTicket::wait(const std::function<void(std::uint64_t)>& progress) {
  std::unique_lock lock(mutex_);
  if (!claimed_ && !ended_) {
    return RelayWaitReport{.ended = true,
                           .received = 0,
                           .complete = false,
                           .reason = "no relay connection arrived for this ticket"};
  }
  while (!ended_) {
    changed_.wait_for(lock, kProgressReportInterval, [this] { return ended_; });
    // Every interval, also when nothing arrived: the coordinator tells a
    // worker waiting on its relay from one that stopped answering
    // (stall_limits.hpp).
    if (!ended_ && progress) {
      const std::uint64_t received = received_;
      lock.unlock();
      progress(received);
      lock.lock();
    }
  }
  return RelayWaitReport{
      .ended = true, .received = received_, .complete = complete_, .reason = reason_};
}

SourceRelays::SourceRelays(SourceRelaysOptions options) : options_(std::move(options)) {
  if (!options_.addresses) {
    options_.addresses = [] { return local_relay_addresses(); };
  }
  if (!options_.dialer) {
    options_.dialer = [](const RelayEndpoint& to, const remote::PairingKey& ticket,
                         const FrameLimits& limits) { return dial_relay(to, ticket, limits); };
  }
}

std::vector<remote::PairingKey> SourceRelays::keys_locked() const {
  std::vector<remote::PairingKey> keys;
  for (const auto& [session, ticket] : tickets_) {
    keys.push_back(ticket->key());
  }
  return keys;
}

RelayAcceptAnswer SourceRelays::accept(const std::string& session_id, const RelayAccept& accept) {
  if (!options_.accept_keys) {
    return RelayAcceptAnswer{.accepted = false,
                             .endpoint = {},
                             .reason = "this worker serves no listener a relay can reach"};
  }
  std::vector<std::string> addresses = options_.addresses();
  if (addresses.empty()) {
    return RelayAcceptAnswer{.accepted = false,
                             .endpoint = {},
                             .reason = "this worker has no address another Mac can reach"};
  }
  const std::lock_guard applying(applying_);
  std::vector<remote::PairingKey> keys;
  {
    const std::lock_guard lock(mutex_);
    if (tickets_.contains(session_id)) {
      throw WorkerError(WorkerErrorCode::protocol, "this session already accepted a relay ticket");
    }
    for (const auto& [session, ticket] : tickets_) {
      if (ticket->key().pairing_id == accept.ticket.pairing_id) {
        throw WorkerError(WorkerErrorCode::protocol,
                          "relay ticket `" + accept.ticket.pairing_id + "` is already held");
      }
    }
    tickets_.emplace(session_id, std::make_shared<RelayTicket>(accept.ticket, accept.blobs));
    keys = keys_locked();
  }
  try {
    const std::uint16_t port = options_.accept_keys(keys);
    return RelayAcceptAnswer{.accepted = true,
                             .endpoint = RelayEndpoint{.addresses = std::move(addresses),
                                                       .port = port},
                             .reason = {}};
  } catch (const std::exception& error) {
    {
      const std::lock_guard lock(mutex_);
      tickets_.erase(session_id);
    }
    return RelayAcceptAnswer{.accepted = false,
                             .endpoint = {},
                             .reason = std::string("the listener cannot take the ticket: ") +
                                       error.what()};
  }
}

std::shared_ptr<RelayTicket> SourceRelays::ticket_of(const std::string& session_id) const {
  const std::lock_guard lock(mutex_);
  const auto found = tickets_.find(session_id);
  return found == tickets_.end() ? nullptr : found->second;
}

std::shared_ptr<RelayTicket> SourceRelays::claim(const PairingProof& proof,
                                                 const std::vector<std::byte>& exporter,
                                                 std::function<void()> close_connection) {
  std::shared_ptr<RelayTicket> found;
  {
    const std::lock_guard lock(mutex_);
    for (const auto& [session, ticket] : tickets_) {
      if (ticket->key().pairing_id == proof.pairing_id) {
        found = ticket;
        break;
      }
    }
  }
  if (!found) {
    throw WorkerError(WorkerErrorCode::refused,
                      "relay ticket `" + proof.pairing_id + "` is not held here");
  }
  if (!verify_pairing_proof(proof, exporter, found->key())) {
    throw WorkerError(WorkerErrorCode::refused,
                      "the proof for relay ticket `" + proof.pairing_id + "` does not verify");
  }
  const std::lock_guard lock(found->mutex_);
  if (found->claimed_ || found->ended_) {
    throw WorkerError(WorkerErrorCode::refused,
                      "relay ticket `" + proof.pairing_id + "` was already used");
  }
  found->claimed_ = true;
  found->close_connection_ = std::move(close_connection);
  return found;
}

RelayLink SourceRelays::dial(const RelayEndpoint& to, const remote::PairingKey& ticket,
                             const FrameLimits& limits) const {
  // The other worker's listener is briefly closed while it changes keys
  // (another coordinator's ticket, a new pairing), as for a coordinator's
  // connect (remote_executor.hpp); waiting does not change who holds the
  // ticket, so only a worker that cannot be reached (no_route) is tried
  // again; anything else ends at once.
  const auto give_up = std::chrono::steady_clock::now() + remote::kDefaultReconnectWindow;
  while (true) {
    try {
      return options_.dialer(to, ticket, limits);
    } catch (const remote::RemoteTransportError& error) {
      if (error.code() != remote::RemoteErrorCode::no_route ||
          std::chrono::steady_clock::now() + remote::kDefaultReconnectPause >= give_up) {
        throw;
      }
    }
    std::this_thread::sleep_for(remote::kDefaultReconnectPause);
  }
}

void SourceRelays::end_session(const std::string& session_id) {
  std::shared_ptr<RelayTicket> ticket;
  {
    const std::lock_guard applying(applying_);
    std::vector<remote::PairingKey> keys;
    {
      const std::lock_guard lock(mutex_);
      const auto found = tickets_.find(session_id);
      if (found == tickets_.end()) {
        return;
      }
      ticket = found->second;
      tickets_.erase(found);
      keys = keys_locked();
    }
    if (options_.accept_keys) {
      try {
        (void)options_.accept_keys(keys);
      } catch (const std::exception&) {
        // The listener reports its own failure; the ticket is gone either way.
      }
    }
  }
  // Ended in the same step that cuts the connection off: a connection that
  // claims the ticket after this finds it ended (claim), so none outlives
  // it. Cut off while the ticket's mutex is held, so a connection that has
  // released itself (and may be freed) is never touched; cutting off only
  // cancels the stream, which takes no lock of the ticket's.
  std::shared_ptr<RelayForward> forward;
  {
    const std::lock_guard lock(ticket->mutex_);
    forward = ticket->forward_;
    if (!ticket->ended_) {
      ticket->ended_ = true;
      ticket->complete_ = false;
      ticket->reason_ = "the coordinator session that accepted the ticket ended";
    }
    if (ticket->close_connection_) {
      ticket->close_connection_();
    }
  }
  ticket->changed_.notify_all();
  if (forward) {
    forward->close();
  }
}

std::size_t SourceRelays::ticket_count() const {
  const std::lock_guard lock(mutex_);
  return tickets_.size();
}

}  // namespace svp::exec::worker
