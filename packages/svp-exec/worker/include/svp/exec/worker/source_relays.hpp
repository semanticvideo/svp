#pragma once

// The relay tickets a worker agent holds (relay_messages.hpp). Shared by
// every session of one agent; thread-safe.
//
//   - RELAY_ACCEPT in a coordinator session adds that session's ticket and
//     makes the agent's session listener accept its secret
//     (SourceRelaysOptions::accept_keys);
//   - the relay connection that proves the ticket (RELAY_OPEN) claims it,
//     once, and reports what it stores;
//   - RELAY_FORWARD in a session that accepted a ticket attaches the forward
//     to that ticket, so the relay connection passes on what it receives;
//   - RELAY_WAIT waits for the ticket to end;
//   - when the coordinator session ends, its ticket ends with it (a relay
//     connection still receiving is cut off), and the listener stops
//     accepting its secret.

#include "svp/exec/frame_limits.hpp"
#include "svp/exec/remote/pairing_key.hpp"
#include "svp/exec/worker/hello_messages.hpp"
#include "svp/exec/worker/relay_forward.hpp"
#include "svp/exec/worker/relay_link.hpp"
#include "svp/exec/worker/relay_messages.hpp"
#include "svp/exec/worker/stall_limits.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace svp::exec::worker {

// How often RELAY_WAIT reports progress: often enough for a coordinator's
// supply progress, which reports at most twice a second, to move smoothly,
// and far inside the coordinator's stall limit (stall_limits.hpp), so a
// worker waiting on its relay is never taken for a stalled one; one small
// frame each time.
inline constexpr std::chrono::milliseconds kRelayProgressInterval{500};

struct SourceRelaysOptions {
  // Makes the session listener accept exactly `tickets` besides its
  // pairings, and returns the port it listens on. Throws when it cannot.
  // Empty: this worker takes no relay (RELAY_ACCEPT is answered not
  // accepted).
  std::function<std::uint16_t(const std::vector<svp::exec::remote::PairingKey>& tickets)>
      accept_keys;
  // Where this worker can be reached; empty: local_relay_addresses().
  std::function<std::vector<std::string>()> addresses;
  // Opens a forward's link; empty: dial_relay. SourceRelays::dial retries
  // it while the other worker cannot be reached (no_route), within the
  // reconnect window (remote_executor.hpp).
  RelayDialer dialer;
  // How long one hop waits on the worker at its other end
  // (stall_limits.hpp): a relay connection for its next chunk, a forward
  // for the next worker to take a chunk or confirm.
  std::chrono::milliseconds stall_limit = kRelayStallLimit;
};

// One accepted ticket.
class RelayTicket {
 public:
  RelayTicket(svp::exec::remote::PairingKey key, std::vector<BlobRef> blobs);

  [[nodiscard]] const svp::exec::remote::PairingKey& key() const noexcept { return key_; }
  [[nodiscard]] const std::vector<BlobRef>& blobs() const noexcept { return blobs_; }

  // The forward the relay connection passes what it receives on to. False,
  // and not kept, once the forward was taken or the ticket ended: nothing
  // would feed or close it; the caller closes it.
  [[nodiscard]] bool set_forward(std::shared_ptr<RelayForward> forward);
  [[nodiscard]] std::shared_ptr<RelayForward> forward() const;
  // The relay connection's forward (null when none was set); no forward is
  // set after this.
  [[nodiscard]] std::shared_ptr<RelayForward> take_forward();
  // When no relay connection claimed the ticket: claims it, so none can
  // any more, ends it incomplete (no relay arrives into this worker, so a
  // RELAY_WAIT answers at once), and hands over its forward (null when none
  // was set). The session that accepted the ticket then receives the blobs
  // from the coordinator itself and feeds the forward. Null once claimed.
  [[nodiscard]] std::shared_ptr<RelayForward> take_forward_if_unclaimed();
  // The relay connection is gone: end_session no longer cuts it off.
  void release_connection();

  // The relay connection stored (or is storing) `bytes` more.
  void received(std::uint64_t bytes);
  // The relay into this worker ended; the first call decides.
  void end(bool complete, std::string reason);

  // Blocks until the ticket ends, calling `progress` with the bytes received
  // so far every kRelayProgressInterval. A ticket no relay connection
  // claimed ends at once, incomplete.
  [[nodiscard]] RelayWaitReport wait(const std::function<void(std::uint64_t)>& progress);

 private:
  friend class SourceRelays;

  svp::exec::remote::PairingKey key_;
  std::vector<BlobRef> blobs_;
  mutable std::mutex mutex_;
  std::condition_variable changed_;
  std::shared_ptr<RelayForward> forward_;
  // Cleared by release_connection before the connection is freed; called
  // only while mutex_ is held, so never after.
  std::function<void()> close_connection_;
  bool claimed_ = false;
  bool forward_taken_ = false;
  bool ended_ = false;
  bool complete_ = false;
  std::string reason_;
  std::uint64_t received_ = 0;
};

class SourceRelays {
 public:
  explicit SourceRelays(SourceRelaysOptions options);

  // RELAY_ACCEPT in session `session_id`. Throws WorkerError(protocol) for a
  // second ticket in one session.
  [[nodiscard]] RelayAcceptAnswer accept(const std::string& session_id, const RelayAccept& accept);

  // The ticket session `session_id` accepted; null when none.
  [[nodiscard]] std::shared_ptr<RelayTicket> ticket_of(const std::string& session_id) const;

  // RELAY_OPEN: the live ticket `proof` names, when the proof verifies over
  // `exporter` and no connection claimed it before; claimed now by the
  // connection `close_connection` cuts off (end_session calls it, until the
  // connection calls RelayTicket::release_connection). Throws
  // WorkerError(refused) otherwise.
  [[nodiscard]] std::shared_ptr<RelayTicket> claim(const PairingProof& proof,
                                                   const std::vector<std::byte>& exporter,
                                                   std::function<void()> close_connection);

  // A forward's link to `to`.
  [[nodiscard]] RelayLink dial(const RelayEndpoint& to, const svp::exec::remote::PairingKey& ticket,
                               const FrameLimits& limits) const;

  // Session `session_id` ended: its ticket ends (incomplete, unless it
  // already ended), its forward and relay connection are closed, and the
  // listener no longer accepts its secret.
  void end_session(const std::string& session_id);

  // Tickets held now.
  [[nodiscard]] std::size_t ticket_count() const;

  // SourceRelaysOptions::stall_limit.
  [[nodiscard]] std::chrono::milliseconds stall_limit() const noexcept {
    return options_.stall_limit;
  }

 private:
  // Caller holds mutex_.
  [[nodiscard]] std::vector<svp::exec::remote::PairingKey> keys_locked() const;

  SourceRelaysOptions options_;
  // Held while the listener's tickets change (accept_keys), so changes apply
  // in order; taken before mutex_, which only guards tickets_ and is never
  // held while the listener changes.
  std::mutex applying_;
  mutable std::mutex mutex_;
  // session id -> its ticket.
  std::map<std::string, std::shared_ptr<RelayTicket>> tickets_;
};

}  // namespace svp::exec::worker
