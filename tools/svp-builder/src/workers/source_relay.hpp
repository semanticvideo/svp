#pragma once

// The source relay of one distributed build (relay_messages.hpp): instead of
// this Mac sending the build's source to every worker, it sends one copy to
// the first worker of a chain, which passes it on to the next as it arrives,
// and so on. This Mac's link then carries the source once, whatever the
// number of workers, and every worker of the chain receives at once.
//
// Each worker's supply thread takes part through its own session, once its
// HELLO, runtime, and model bundles are done:
//
//   1. It asks which of the blobs its worker lacks (BLOB_HAVE, which also
//      pins them there) and arrives. Once every member has arrived or left,
//      the chain is planned: the members that arrived, in member order,
//      whose worker speaks protocol 1.3 or later and lacks every blob. With
//      fewer than two there is no chain.
//   2. Every chain worker after the first accepts a ticket of its own, made
//      for this build (RELAY_ACCEPT), and says where it can be reached.
//   3. Once all have answered, every chain worker whose next worker accepted
//      connects to it (RELAY_FORWARD).
//   4. Once all have answered, a worker whose previous worker connected to
//      it waits for its relay (RELAY_WAIT), reporting progress; every other
//      chain worker heads a run of the chain and is sent the blobs by this
//      Mac, as each passes them on.
//
// Whatever the relay did not deliver, the worker's supply then sends
// directly, as without a relay (worker_supplies.hpp send_blobs): a link that
// failed to connect or broke part way costs that worker, and the ones after
// it in the run, the direct copy they would have had anyway; no outcome
// depends on the relay.
//
// Every wait ends: a member that fails, or never reaches its session, leaves
// (SourceRelaySeat), and a phase never waits for one that left.

#include "svp/exec/worker/coordinator_session.hpp"
#include "svp/exec/worker/hello_messages.hpp"
#include "svp/exec/worker/relay_messages.hpp"
#include "svp/exec/worker/transfer_messages.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace svp::builder::workers {

// How one worker's blobs came through the relay.
struct RelayPart {
  // Bytes its worker stored from the relay: every blob's, or 0.
  std::uint64_t bytes_relayed = 0;
  // Why the relay did not deliver to it, or passed nothing on from it;
  // empty when there was nothing to say (no chain, or all went well).
  std::string note;
};

class SourceRelay {
 public:
  // Members 0 .. members-1 (the workers whose supply starts first,
  // worker_cap.hpp); `blobs` are relayed (the build's source). `log` hears
  // the chain once it is planned; it may be empty.
  SourceRelay(std::size_t members, std::vector<svp::exec::worker::BlobRef> blobs,
              std::function<void(const std::string&)> log);

  // Member `member`'s part, over its worker's session after HELLO (`ack`),
  // runtime, and model bundles. `progress` hears the bytes its worker has
  // received by relay so far. Blocks until the relay into its worker ended,
  // or until it is to send the blobs itself. Rethrows what the session
  // throws, after leaving.
  [[nodiscard]] RelayPart take_part(std::size_t member,
                                    svp::exec::worker::WorkerSessionClient& client,
                                    const svp::exec::worker::WorkerHelloAck& ack,
                                    const std::function<void(std::uint64_t)>& progress);

  // Member `member` takes no part (any more): no phase waits for it. Nothing
  // for one that is not a member or already left.
  void leave(std::size_t member);

  [[nodiscard]] std::size_t members() const noexcept { return members_.size(); }

 private:
  enum class Phase { arriving, accepting, forwarding, receiving, done };

  struct Member {
    Phase reached = Phase::arriving;
    bool left = false;
    bool eligible = false;
    // Its position in the chain, once planned.
    std::optional<std::size_t> position;
  };

  struct Hop {
    std::size_t member = 0;
    svp::exec::remote::PairingKey ticket;
    std::optional<svp::exec::worker::RelayEndpoint> accepted;
    std::string accept_problem;
    bool connected = false;
    std::string connect_problem;
  };

  // Caller holds mutex_. Marks `member` as having finished `phase`.
  void reach_locked(std::size_t member, Phase phase);
  // Blocks until every member left or reached past `phase`.
  void wait_all_past(std::unique_lock<std::mutex>& lock, Phase phase);
  // Caller holds mutex_; runs once, when every member arrived or left.
  void plan_locked();

  std::vector<svp::exec::worker::BlobRef> blobs_;
  std::function<void(const std::string&)> log_;
  std::mutex mutex_;
  std::condition_variable changed_;
  std::vector<Member> members_;
  bool planned_ = false;
  std::vector<Hop> chain_;
};

// One member's place in the relay, left when it goes out of scope however
// its supply ends (SourceRelay::leave). Null relay: no part to take.
class SourceRelaySeat {
 public:
  SourceRelaySeat(SourceRelay* relay, std::size_t member,
                  std::function<void(std::uint64_t)> progress)
      : relay_(relay), member_(member), progress_(std::move(progress)) {}
  ~SourceRelaySeat();
  SourceRelaySeat(const SourceRelaySeat&) = delete;
  SourceRelaySeat& operator=(const SourceRelaySeat&) = delete;

  // SourceRelay::take_part for this seat's member; nothing without a relay.
  [[nodiscard]] RelayPart take_part(svp::exec::worker::WorkerSessionClient& client,
                                    const svp::exec::worker::WorkerHelloAck& ack);

 private:
  SourceRelay* relay_;
  std::size_t member_;
  std::function<void(std::uint64_t)> progress_;
};

}  // namespace svp::builder::workers
