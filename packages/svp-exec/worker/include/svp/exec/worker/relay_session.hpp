#pragma once

// The receiving side of one hop of a source relay (relay_messages.hpp): a
// connection on the session listener whose first frame is RELAY_OPEN.
//
//   1. The ticket the proof names is claimed (source_relays.hpp); a proof
//      that does not verify, or a ticket not held or already used, is
//      answered with ERROR and the connection ends.
//   2. The ticket's blobs arrive in order as BLOB_PUT chunks. Each chunk is
//      first passed on to the ticket's forward, when the coordinator set one
//      (relay_forward.hpp), then stored through this connection's own
//      BlobReceiver: verified per chunk and whole before it enters the CAS.
//      Anything but the next chunk of the ticket's blobs ends the relay.
//   3. Once every blob is stored, RELAY_DONE {complete} goes back to the
//      sender, then the forward finishes (the next worker confirms), and the
//      ticket ends complete, which answers the coordinator's RELAY_WAIT.
//      However the relay ends early, the ticket ends incomplete with why,
//      the sender is told when it can be, and the forward is closed, so the
//      worker after this one ends too and is sent its copy another way.
//
// Nothing here runs a task or touches a runtime: the connection can only
// put the ticket's blobs.

#include "svp/exec/frame.hpp"
#include "svp/exec/frame_stream.hpp"
#include "svp/exec/worker/agent_session.hpp"

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace svp::exec::worker {

struct RelaySessionOutcome {
  // The ticket's id; empty when the open was refused before one was known.
  std::string ticket_id;
  bool complete = false;
  std::uint64_t received = 0;
  // Why the relay did not complete; empty when it did.
  std::string reason;
};

// Serves the connection `open` began. `exporter` is the connection's TLS
// exporter (pairing_proof.hpp); `close_connection` cuts it off, from any
// thread; `session_id` names its scratch directory.
RelaySessionOutcome serve_relay_session(AgentCore& core, const Frame& open, FrameReader& input,
                                        FrameWriter& output,
                                        const std::vector<std::byte>& exporter,
                                        const std::function<void()>& close_connection,
                                        const std::string& session_id);

}  // namespace svp::exec::worker
