#pragma once

// How long a copy to a worker may wait on its peer before the peer counts as
// stalled (stall_guard.hpp): one that keeps its connection open but stops
// reading or sending, such as a hung process, which TCP keepalive
// (transport_policy.hpp) does not detect because the Mac still answers.
//
// The coordinator times every wait for a worker of protocol 1.4 or later: a
// frame written, an answer read. A worker's own work on what it received
// (verifying and storing a finished blob, installing a runtime or model
// bundle) grows with the data, so such a worker reports WORKING every
// kProgressReportInterval while it works (transfer_messages.hpp), from a
// thread of its own, and the coordinator times each wait between two
// reports: a worker that freezes during that work stops reporting and is
// cut off. For an older worker, which does not report, the coordinator's
// waits for that work stay untimed (coordinator_session.hpp).
//
// A relay hop times every wait, also the next worker finishing a blob: the
// sender has just verified and stored the same blob itself, so it waits only
// for how much longer the next worker takes. Past the limit only the hop
// ends, and every worker after it is sent its copy directly.

#include "svp/exec/remote/remote_executor.hpp"
#include "svp/exec/remote/transport_policy.hpp"

#include <chrono>

namespace svp::exec::worker {

// One hop of a source relay (relay_messages.hpp): a relay connection that
// brings no chunk, or a next worker that takes no chunk or sends no
// RELAY_DONE, within this ends that hop, and the workers after it are sent
// their copies directly. A receiver waits longest for its first chunk: it
// connects while the coordinator still sets the chain's other forwards, each
// of which may take the reconnect window plus a handshake
// (remote_executor.hpp, transport_policy.hpp) before any blob flows.
// Three times that, so a healthy chain is never cut while it forms. Ending a
// hop never fails a build or leaves a worker out: what the relay does not
// deliver is sent directly.
inline constexpr std::chrono::milliseconds kRelayStallLimit =
    3 * (svp::exec::remote::kDefaultReconnectWindow +
         svp::exec::remote::kDefaultHandshakeTimeout);

// The coordinator's supply session with one worker (worker_supplies.hpp): a
// worker that takes no frame or sends no answer within this is cut off and
// left out of the build. Twice the relay's limit: a head worker whose
// forward to a stalled next worker blocks its reading gives that forward up
// (kRelayStallLimit) well before its coordinator would give up on it, and a
// RELAY_FORWARD answer, which waits for the forward to connect (the reconnect
// window, a handshake, and the next worker's answer within the relay's
// limit), always arrives within it.
inline constexpr std::chrono::milliseconds kSupplyStallLimit = 2 * kRelayStallLimit;

// How often a worker reports to a coordinator that waits on it: RELAY_WAIT
// progress while its relay receives (relay_messages.hpp), WORKING while it
// works on a put (transfer_messages.hpp). Often enough for a coordinator's
// supply progress, which reports at most twice a second, to move smoothly,
// and far inside kSupplyStallLimit, so a worker that reports is never taken
// for a stalled one; one small frame each time.
inline constexpr std::chrono::milliseconds kProgressReportInterval{500};

}  // namespace svp::exec::worker
