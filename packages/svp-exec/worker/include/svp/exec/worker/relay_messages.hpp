#pragma once

// Source relay messages (worker protocol 1.3). A coordinator sending the same
// blobs to several workers (a build's source) sends them once: the first
// worker of a chain passes each chunk on to the next as it arrives, that one
// to the next, and so on, so the coordinator's link carries one copy instead
// of one per worker. Every worker still verifies each chunk and the whole
// blob before it enters its CAS (blob_receiver.hpp).
//
// Each hop of a chain has its own ticket: a random id and 256-bit secret the
// coordinator makes for that build and sends only over its proven sessions.
// While the ticket lives, the receiving worker accepts its secret as a TLS
// pre-shared key on its session listener (pairings_server.hpp); the sending
// worker dials it with that key and proves the ticket in-band, bound to the
// connection (pairing_proof.hpp). A ticket admits one connection, which may
// only put the ticket's blobs; it never opens a coordinator session.
//
// Coordinator -> worker, in a coordinator session:
//
// RELAY_ACCEPT  {"blobs":[BlobRef...],"ticket":{"id","secret":"<64 hex>"}}
//               The worker will receive `blobs` from another worker holding
//               the ticket. Answered once its listener accepts the ticket:
//               {"accepted":true,"addresses":["<literal>"...],"port":n}
//               (the addresses it can be reached at, and its listener's
//               port), or {"accepted":false,"reason":"..."}. One ticket per
//               session; a second RELAY_ACCEPT ends the session with ERROR.
// RELAY_FORWARD {"blobs":[BlobRef...],"ticket":{"id","secret"},
//                "to":{"addresses":[...],"port":n}}
//               The worker passes `blobs` on to the worker at `to` as it
//               receives them: from this session's BLOB_PUT, or from its own
//               relay when this session accepted a ticket. Answered once the
//               other worker took the connection: {"connected":true}, or
//               {"connected":false,"reason":"..."}.
// RELAY_WAIT    {}
//               Answered with RELAY_WAIT reports while this session's ticket
//               receives: {"kind":"progress","received":n} (bytes stored or
//               being stored) every kProgressReportInterval, also when no
//               byte arrived (stall_limits.hpp), then {"kind":"end",
//               "complete":bool,"received":n,"reason":"..."}, sent once the
//               relay into this worker ended and so did its own forward, if
//               any. A hop that stops moving ends within kRelayStallLimit
//               (stall_limits.hpp). A session
//               whose ticket no relay connection claimed ends at once,
//               incomplete: none arrived yet, or the session's own BLOB_PUT
//               took the relay's place.
//
// Worker -> worker, on a ticket's connection:
//
// RELAY_OPEN    {"ticket":{"id","proof":"<64 hex>"}}
//               First frame: the ticket's proof over this connection's TLS
//               exporter. Answered {"accepted":true} once the receiving
//               worker holds the connection for that ticket; anything else
//               is ERROR. Then the sender sends the ticket's blobs, in
//               order, as BLOB_PUT chunks.
// RELAY_DONE    {"complete":bool,"reason":"..."}
//               The receiver's last frame: every blob stored (complete), or
//               why the relay ended.
//
// All bodies are strict: unknown members are rejected.

#include "svp/exec/frame.hpp"
#include "svp/exec/remote/pairing_key.hpp"
#include "svp/exec/worker/hello_messages.hpp"
#include "svp/exec/worker/transfer_messages.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace svp::exec::worker {

// A ticket id names the TLS identity: "svpr-" and 32 hex, inside the PSK
// identity rules (pairing_key.hpp).
inline constexpr std::string_view kRelayTicketIdPrefix = "svpr-";
// 128 random bits keep ids unique among every ticket any worker holds.
inline constexpr std::size_t kRelayTicketIdRandomBytes = 16;

// A new ticket: a random id and a random secret of kMinPairingSecretBytes.
[[nodiscard]] svp::exec::remote::PairingKey make_relay_ticket();

// Where a worker can be dialed: address literals (IPv4, or IPv6 that is not
// link-local) and its session listener's port.
struct RelayEndpoint {
  std::vector<std::string> addresses;
  std::uint16_t port = 0;

  bool operator==(const RelayEndpoint&) const = default;
};

// RELAY_ACCEPT
struct RelayAccept {
  svp::exec::remote::PairingKey ticket;
  std::vector<BlobRef> blobs;
};
[[nodiscard]] Frame make_relay_accept_frame(const RelayAccept& accept);
[[nodiscard]] RelayAccept relay_accept_from_frame(const Frame& frame);

struct RelayAcceptAnswer {
  bool accepted = false;
  RelayEndpoint endpoint;
  std::string reason;

  bool operator==(const RelayAcceptAnswer&) const = default;
};
[[nodiscard]] Frame make_relay_accept_answer_frame(const RelayAcceptAnswer& answer);
[[nodiscard]] RelayAcceptAnswer relay_accept_answer_from_frame(const Frame& frame);

// RELAY_FORWARD
struct RelayForwardRequest {
  svp::exec::remote::PairingKey ticket;
  std::vector<BlobRef> blobs;
  RelayEndpoint to;
};
[[nodiscard]] Frame make_relay_forward_frame(const RelayForwardRequest& forward);
[[nodiscard]] RelayForwardRequest relay_forward_from_frame(const Frame& frame);

struct RelayForwardAnswer {
  bool connected = false;
  std::string reason;

  bool operator==(const RelayForwardAnswer&) const = default;
};
[[nodiscard]] Frame make_relay_forward_answer_frame(const RelayForwardAnswer& answer);
[[nodiscard]] RelayForwardAnswer relay_forward_answer_from_frame(const Frame& frame);

// RELAY_WAIT
[[nodiscard]] Frame make_relay_wait_frame();
// Throws ExecError unless `frame` is the query.
void relay_wait_from_frame(const Frame& frame);

struct RelayWaitReport {
  // False: progress; true: the end.
  bool ended = false;
  std::uint64_t received = 0;
  bool complete = false;
  std::string reason;

  bool operator==(const RelayWaitReport&) const = default;
};
[[nodiscard]] Frame make_relay_wait_report_frame(const RelayWaitReport& report);
[[nodiscard]] RelayWaitReport relay_wait_report_from_frame(const Frame& frame);

// RELAY_OPEN
[[nodiscard]] Frame make_relay_open_frame(const PairingProof& ticket);
[[nodiscard]] PairingProof relay_open_from_frame(const Frame& frame);
[[nodiscard]] Frame make_relay_open_answer_frame();
// Throws ExecError unless `frame` is the answer.
void relay_open_answer_from_frame(const Frame& frame);

// RELAY_DONE
struct RelayDone {
  bool complete = false;
  std::string reason;

  bool operator==(const RelayDone&) const = default;
};
[[nodiscard]] Frame make_relay_done_frame(const RelayDone& done);
[[nodiscard]] RelayDone relay_done_from_frame(const Frame& frame);

}  // namespace svp::exec::worker
