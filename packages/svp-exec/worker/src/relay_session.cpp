#include "svp/exec/worker/relay_session.hpp"

#include "svp/exec/exec_error.hpp"
#include "svp/exec/worker/blob_receiver.hpp"
#include "svp/exec/worker/relay_messages.hpp"
#include "svp/exec/worker/source_relays.hpp"
#include "svp/exec/worker/stall_guard.hpp"
#include "svp/exec/worker/worker_error.hpp"

#include <filesystem>

namespace svp::exec::worker {
namespace {

void send_error(FrameWriter& output, std::string_view code, std::string_view message) {
  try {
    output.write(Frame{.type = MessageType::error,
                       .body = nlohmann::json{{"code", std::string(code)},
                                              {"message", std::string(message)}},
                       .payloads = {}});
  } catch (const ExecError&) {
    // The sender is gone; nothing to report to.
  }
}

// Receives the ticket's blobs in order; returns once every one is stored.
// The ticket's forward is taken with the first chunk: the coordinator sets
// every forward of a chain before any blob flows, while relay connections
// may open before their own worker's forward is set. Each chunk is waited
// for at most the relay's stall limit (`stall`). Throws WorkerError or
// ExecError naming why it could not.
void receive_blobs(RelayTicket& ticket, StallGuard& stall, FrameReader& input,
                   BlobReceiver& receiver, std::shared_ptr<RelayForward>& forward,
                   std::uint64_t& received) {
  std::size_t next_blob = 0;
  std::uint64_t next_offset = 0;
  const std::vector<BlobRef>& blobs = ticket.blobs();
  while (next_blob < blobs.size()) {
    const std::optional<Frame> frame = stall.read(input);
    if (!frame) {
      throw WorkerError(WorkerErrorCode::io,
                        "the sending worker closed the relay before every blob arrived");
    }
    const BlobPut put = blob_put_from_frame(*frame);
    const BlobChunk* chunk = std::get_if<BlobChunk>(&put);
    if (chunk == nullptr || chunk->blob != blobs[next_blob] || chunk->offset != next_offset) {
      throw WorkerError(WorkerErrorCode::protocol,
                        "the relay sent something other than the next chunk of its blobs");
    }
    const FramePayload& bytes = frame->payloads.front();
    if (next_blob == 0 && next_offset == 0) {
      forward = ticket.take_forward();
    }
    if (forward != nullptr) {
      forward->pass(*chunk, bytes);
    }
    receiver.put_chunk(*chunk, bytes);
    ticket.received(bytes.size());
    received += bytes.size();
    next_offset += bytes.size();
    if (next_offset == chunk->blob.bytes) {
      ++next_blob;
      next_offset = 0;
    }
  }
}

// The relay into this worker ended before any blob arrived: the forward set
// on its ticket ends with it, so the next worker does not wait on it, and
// none is set after.
void end_before_blobs(RelayTicket& ticket, const std::string& reason) {
  if (const std::shared_ptr<RelayForward> forward = ticket.take_forward()) {
    forward->close();
  }
  ticket.end(false, reason);
}

}  // namespace

RelaySessionOutcome serve_relay_session(AgentCore& core, const Frame& open, FrameReader& input,
                                        FrameWriter& output,
                                        const std::vector<std::byte>& exporter,
                                        const std::function<void()>& close_connection,
                                        const std::string& session_id) {
  RelaySessionOutcome outcome;
  std::shared_ptr<RelayTicket> ticket;
  // However this returns, the ticket no longer cuts off the connection,
  // which the caller frees afterwards.
  struct ReleaseConnection {
    explicit ReleaseConnection(std::shared_ptr<RelayTicket>& claimed) : ticket(claimed) {}
    std::shared_ptr<RelayTicket>& ticket;
    ReleaseConnection(const ReleaseConnection&) = delete;
    ReleaseConnection& operator=(const ReleaseConnection&) = delete;
    ~ReleaseConnection() {
      if (ticket) {
        ticket->release_connection();
      }
    }
  } const release{ticket};
  try {
    const PairingProof proof = relay_open_from_frame(open);
    outcome.ticket_id = proof.pairing_id;
    ticket = core.relays().claim(proof, exporter, close_connection);
    output.write(make_relay_open_answer_frame());
  } catch (const WorkerError& error) {
    send_error(output, worker_error_code_name(error.code()), error.what());
    outcome.reason = error.what();
    if (ticket) {
      end_before_blobs(*ticket, outcome.reason);
    }
    return outcome;
  } catch (const ExecError& error) {
    send_error(output, "protocol_error", error.what());
    outcome.reason = error.what();
    if (ticket) {
      end_before_blobs(*ticket, outcome.reason);
    }
    return outcome;
  }

  std::shared_ptr<RelayForward> forward;
  const std::filesystem::path scratch = core.layout().sessions() / session_id;
  try {
    {
      // Stopped before this returns, so it never cuts a connection the
      // caller has freed.
      StallGuard stall(core.relays().stall_limit(), close_connection, "the sending worker");
      BlobReceiver receiver(scratch / "incoming", core.cas());
      receive_blobs(*ticket, stall, input, receiver, forward, outcome.received);
    }
    outcome.complete = true;
  } catch (const std::exception& error) {
    outcome.reason = error.what();
  }
  std::error_code ignored;
  std::filesystem::remove_all(scratch, ignored);

  // The sender first, so it is not held up by the worker after this one.
  try {
    output.write(make_relay_done_frame(RelayDone{.complete = outcome.complete,
                                                 .reason = outcome.reason}));
  } catch (const ExecError&) {
    // The sender is gone; what was stored here stays stored.
  }
  std::string reason = outcome.reason;
  if (!forward) {
    // Ended before a chunk arrived: the forward set meanwhile ends too, and
    // none is set after.
    forward = ticket->take_forward();
  }
  if (forward && !outcome.complete) {
    forward->close();
  } else if (forward) {
    if (const std::string failure = forward->finish(); !failure.empty()) {
      // This worker holds every blob; only the next one did not get them here.
      reason = "stored here, but not passed on: " + failure;
    }
  }
  ticket->end(outcome.complete, reason);
  return outcome;
}

}  // namespace svp::exec::worker
