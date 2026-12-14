#include "relay_test_agents.hpp"
#include "svp/exec/worker/blob_receiver.hpp"

#include <future>

namespace {

using namespace svp::exec;
using namespace svp::exec::worker;
using namespace svp::exec::worker::test;
namespace fs = std::filesystem;

struct Ack final : FrameReader {
  std::optional<Frame> read() override { return make_relay_open_answer_frame(); }
};

struct Sink final : FrameWriter {
  void write(const Frame&) override {}
};

// Neither side can finish first in a serial loop. The deadline only rescues a
// broken implementation so the test reports the missing overlap.
struct Gate {
  std::promise<void> writing, reading_next;
  std::atomic<bool> overlapped{}, failed{};
};

struct BrokenLink final : FrameWriter {
  explicit BrokenLink(Gate& gate) : gate(gate) {}
  void write(const Frame& frame) override {
    if (frame.type != MessageType::blob_put) return;
    gate.writing.set_value();
    gate.overlapped = gate.reading_next.get_future().wait_for(kTestRelayStallLimit) ==
                      std::future_status::ready;
    gate.failed = true;
    throw ExecError(ExecErrorCode::frame_truncated, "link broke during send");
  }
  Gate& gate;
};

struct Source final : FrameReader {
  explicit Source(Gate& gate) : gate(gate) {}
  Gate& gate;
  const FramePayload data = svp::exec::test::to_bytes("abc");
  const BlobRef ref = blob_ref_for(data);
  std::size_t next{};
  bool bounded = false;

  std::optional<Frame> read() override {
    if (next == 1) {
      if (gate.writing.get_future().wait_for(kTestRelayStallLimit) != std::future_status::ready)
        throw std::runtime_error("sender never started");
      gate.reading_next.set_value();
    }
    if (next == 2) bounded = gate.failed.load();
    const auto offset = next++;
    return make_blob_chunk_frame({ref, offset}, {data.at(offset)});
  }
};

void test_overlap_and_broken_link() {
  Gate gate;
  Source input(gate);
  Sink output;
  Agents agents;
  Agent& agent = agents.add("relay");
  auto& relays = agent.core->relays();
  const auto key = make_relay_ticket();
  const auto exporter = exporter_for(1);
  const std::vector<BlobRef> blobs{input.ref};
  expect(relays.accept("session", {key, blobs}).accepted, "relay accepted");
  const auto ticket = relays.ticket_of("session");
  RelayLink link{.reader = std::make_unique<Ack>(), .writer = std::make_unique<BrokenLink>(gate),
                 .exporter = exporter};
  expect(ticket->set_forward(std::make_shared<RelayForward>(
             std::move(link), make_relay_ticket(), blobs, kTestRelayStallLimit)), "link attached");
  const auto outcome = serve_relay_session(*agent.core,
      make_relay_open_frame(make_pairing_proof(key, exporter)), input, output, exporter, [] {});
  expect(gate.overlapped && input.bounded, "one read ahead while writing, never two");
  expect(outcome.complete && agent.holds(input.ref), "the local copy finishes after link failure");
  expect(!ticket->wait({}).reason.empty(), "the next hop's failure is reported");
  relays.end_session("session");
}

void test_invalid_wire_chunk(bool truncated) {
  Agents agents;
  Agent& agent = agents.add("relay");
  const auto data = svp::exec::test::to_bytes("split");
  const BlobRef ref = blob_ref_for(data);
  const auto key = make_relay_ticket();
  const auto exporter = exporter_for(1);
  auto& relays = agent.core->relays();
  expect(relays.accept("session", {key, {ref}}).accepted, "relay accepted");
  FrameChannel channel;
  channel.left_writer->write(make_blob_chunk_frame({ref, 0}, {data.front()}));
  auto wire = encode_frame(make_blob_chunk_frame({ref, 1}, FramePayload(data.begin() + 1, data.end())));
  if (truncated) wire.pop_back();
  else wire.back() ^= std::byte{1};
  expect(::write(channel.fds[0], wire.data(), wire.size()) == static_cast<ssize_t>(wire.size()),
         "sent malformed second chunk");
  ::shutdown(channel.fds[0], SHUT_WR);
  const auto outcome = serve_relay_session(*agent.core,
      make_relay_open_frame(make_pairing_proof(key, exporter)), *channel.right_reader,
      *channel.right_writer, exporter, [] {});
  expect(!outcome.complete && outcome.received == 1 && !agent.holds(ref),
         "bad or interrupted second frame never reaches storage");
  expect(fs::is_empty(agent.core->cas().root() / "pending"), "abandoned chunk removed");
  relays.end_session("session");
}

void test_changed_pending_file() {
  Agents agents;
  Agent& agent = agents.add("receiver");
  BlobReceiver receiver(agent.core->cas());
  const auto data = svp::exec::test::to_bytes("file");
  const auto ref = blob_ref_for(data);
  const auto pending = receiver.cas().root() / "pending";
  receiver.put_chunk({ref, 0}, std::span(data).first(1));
  expect(!agent.holds(ref), "unfinished source not visible");
  const auto partial = fs::directory_iterator(pending)->path();
  std::fstream(partial, std::ios::in | std::ios::out | std::ios::binary).put('X');
  expect_worker_error(WorkerErrorCode::verification,
      [&] { receiver.put_chunk({ref, 1}, std::span(data).subspan(1)); },
      "read-back rejects changed stored bytes even when the stream hash is correct");
  expect(!agent.holds(ref) && fs::is_empty(pending), "corrupt file discarded");
}

}  // namespace

int main() {
  return run_tests("svp-exec-worker-relay-pipeline-tests",
                   {{"bounded overlap and downstream failure", test_overlap_and_broken_link},
                    {"truncated chunk", [] { test_invalid_wire_chunk(true); }},
                    {"bad chunk hash", [] { test_invalid_wire_chunk(false); }},
                    {"pending file modified", test_changed_pending_file}});
}
