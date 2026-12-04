// The source relay between workers (relay_messages.hpp, source_relays.hpp,
// relay_forward.hpp, relay_session.hpp, agent_session.hpp): every agent here
// is an AgentCore in this process, sessions run over socket pairs, and a
// forward's dialer connects to the other agent's relay session directly.

#include "svp/exec/worker/agent_session.hpp"
#include "svp/exec/worker/coordinator_session.hpp"
#include "svp/exec/worker/relay_messages.hpp"
#include "svp/exec/worker/relay_session.hpp"
#include "svp/exec/worker/source_relays.hpp"
#include "svp/exec/worker/stall_guard.hpp"
#include "relay_test_agents.hpp"

#include <atomic>
#include <csignal>
#include <fstream>
#include <map>
#include <random>
#include <thread>

namespace {

using namespace svp::exec;
using namespace svp::exec::worker;
using namespace svp::exec::worker::test;
using svp::exec::test::expect_exec_error;
namespace remote = svp::exec::remote;
namespace fs = std::filesystem;

// The chain head -> middle -> tail, set up as a coordinator does it.
struct Chain {
  remote::PairingKey to_middle = make_relay_ticket();
  remote::PairingKey to_tail = make_relay_ticket();
  RelayAcceptAnswer middle_accepted;
  RelayAcceptAnswer tail_accepted;
  RelayForwardAnswer head_connected;
  RelayForwardAnswer middle_connected;

  Chain(Session& head, Session& middle, Session& tail, const std::vector<BlobRef>& blobs) {
    middle_accepted = middle.client().relay_accept({.ticket = to_middle, .blobs = blobs});
    tail_accepted = tail.client().relay_accept({.ticket = to_tail, .blobs = blobs});
    // Both forwards at once, as the coordinator's threads send them.
    std::thread middle_forward([&] {
      middle_connected = middle.client().relay_forward(
          {.ticket = to_tail, .blobs = blobs, .to = tail_accepted.endpoint});
    });
    head_connected = head.client().relay_forward(
        {.ticket = to_middle, .blobs = blobs, .to = middle_accepted.endpoint});
    middle_forward.join();
  }
};

void test_messages_round_trip() {
  const remote::PairingKey ticket = make_relay_ticket();
  expect(ticket.pairing_id.starts_with(kRelayTicketIdPrefix), "a ticket id has its prefix");
  expect(ticket.secret.size() == remote::kMinPairingSecretBytes, "a ticket secret is 256 bits");
  expect(make_relay_ticket().pairing_id != ticket.pairing_id, "tickets are unique");
  const BlobRef blob = blob_ref_for(std::vector<std::byte>(3, std::byte{1}));

  const RelayAccept accept = relay_accept_from_frame(make_relay_accept_frame({ticket, {blob}}));
  expect(accept.ticket.pairing_id == ticket.pairing_id && accept.ticket.secret == ticket.secret &&
             accept.blobs == std::vector<BlobRef>{blob},
         "RELAY_ACCEPT");
  const RelayAcceptAnswer accepted{.accepted = true,
                                   .endpoint = {.addresses = {"192.0.2.7", "2001:db8::7"},
                                                .port = 7461},
                                   .reason = {}};
  expect(relay_accept_answer_from_frame(make_relay_accept_answer_frame(accepted)) == accepted,
         "RELAY_ACCEPT accepted");
  const RelayAcceptAnswer refused{.accepted = false, .endpoint = {}, .reason = "no"};
  expect(relay_accept_answer_from_frame(make_relay_accept_answer_frame(refused)) == refused,
         "RELAY_ACCEPT refused");
  const RelayForwardRequest forward =
      relay_forward_from_frame(make_relay_forward_frame({ticket, {blob}, accepted.endpoint}));
  expect(forward.to == accepted.endpoint && forward.blobs == std::vector<BlobRef>{blob},
         "RELAY_FORWARD");
  for (const RelayForwardAnswer answer : {RelayForwardAnswer{.connected = true, .reason = {}},
                                          RelayForwardAnswer{.connected = false, .reason = "x"}}) {
    expect(relay_forward_answer_from_frame(make_relay_forward_answer_frame(answer)) == answer,
           "RELAY_FORWARD answer");
  }
  relay_wait_from_frame(make_relay_wait_frame());
  for (const RelayWaitReport report :
       {RelayWaitReport{.ended = false, .received = 9, .complete = false, .reason = {}},
        RelayWaitReport{.ended = true, .received = 12, .complete = true, .reason = "r"}}) {
    expect(relay_wait_report_from_frame(make_relay_wait_report_frame(report)) == report,
           "RELAY_WAIT report");
  }
  const PairingProof proof{.pairing_id = ticket.pairing_id, .proof = std::string(64, 'a')};
  expect(relay_open_from_frame(make_relay_open_frame(proof)) == proof, "RELAY_OPEN");
  relay_open_answer_from_frame(make_relay_open_answer_frame());
  const RelayDone done{.complete = false, .reason = "why"};
  expect(relay_done_from_frame(make_relay_done_frame(done)) == done, "RELAY_DONE");

  // Strict bodies and well-formed tickets.
  Frame extra = make_relay_wait_frame();
  extra.body["more"] = 1;
  expect_exec_error(ExecErrorCode::unknown_field, [&] { relay_wait_from_frame(extra); },
                    "an unknown member is rejected");
  Frame short_secret = make_relay_accept_frame({ticket, {blob}});
  short_secret.body["ticket"]["secret"] = "abcd";
  expect_exec_error(ExecErrorCode::invalid_value,
                    [&] { (void)relay_accept_from_frame(short_secret); },
                    "a ticket secret must be 256 bits");
  Frame pairing_id = make_relay_accept_frame({ticket, {blob}});
  pairing_id.body["ticket"]["id"] = "svpw-0123456789abcdef01234567";
  expect_exec_error(ExecErrorCode::invalid_value,
                    [&] { (void)relay_accept_from_frame(pairing_id); },
                    "a ticket id must be a relay ticket's");
  Frame no_port = make_relay_forward_frame({ticket, {blob}, accepted.endpoint});
  no_port.body["to"]["port"] = 0;
  expect_exec_error(ExecErrorCode::invalid_value,
                    [&] { (void)relay_forward_from_frame(no_port); }, "a port must be a port");
}

void test_relay_needs_protocol_1_3() {
  expect(worker_accepts_source_relay(kWorkerProtocolVersion), "this protocol relays");
  expect(!worker_accepts_source_relay({.major = 1, .minor = 2}), "1.2 does not");
  expect(!worker_accepts_source_relay({.major = 2, .minor = 3}), "another major does not");
}

void test_a_chain_delivers_every_copy() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  Agent& c = agents.add("c");
  const SourceFile file(kBlobBytes);
  const std::vector<BlobRef> blobs{file.source.ref};
  Session head(a);
  Session middle(b);
  Session tail(c);
  const Chain chain(head, middle, tail, blobs);
  expect(chain.middle_accepted.accepted && chain.tail_accepted.accepted, "both tickets accepted");
  expect(chain.middle_accepted.endpoint ==
             RelayEndpoint{.addresses = {"b"}, .port = 7461},
         "the accepting worker says where it is reached");
  expect(chain.head_connected.connected, "the head connects: " + chain.head_connected.reason);
  expect(chain.middle_connected.connected,
         "the middle connects: " + chain.middle_connected.reason);
  {
    const std::lock_guard lock(b.mutex);
    expect(b.key_changes.size() == 1 &&
               b.key_changes.front() == std::vector<std::string>{chain.to_middle.pairing_id},
           "the listener accepts the ticket");
  }

  std::vector<std::uint64_t> middle_progress;
  RelayWaitReport middle_end;
  RelayWaitReport tail_end;
  std::thread middle_wait([&] {
    middle_end = middle.client().relay_wait(
        [&](std::uint64_t received) { middle_progress.push_back(received); });
  });
  std::thread tail_wait([&] { tail_end = tail.client().relay_wait({}); });
  TransferStats head_stats;
  head.client().send_blobs({file.source}, head_stats);
  middle_wait.join();
  tail_wait.join();

  expect(head_stats.bytes_sent == kBlobBytes, "the coordinator sends one copy");
  expect(middle_end.complete && middle_end.received == kBlobBytes,
         "the middle received it all: " + middle_end.reason);
  expect(middle_end.reason.empty(), "and passed it on: " + middle_end.reason);
  expect(tail_end.complete && tail_end.received == kBlobBytes,
         "the tail received it all: " + tail_end.reason);
  expect(std::is_sorted(middle_progress.begin(), middle_progress.end()),
         "progress only grows");
  expect(a.holds(file.source.ref) && b.holds(file.source.ref) && c.holds(file.source.ref),
         "every worker holds the verified blob");
  for (Session* session : {&middle, &tail}) {
    TransferStats stats;
    session->client().send_blobs({file.source}, stats);
    expect(stats.bytes_sent == 0 && stats.blobs_already_present == 1,
           "nothing is left to send directly");
  }
  middle.end();
  {
    const std::lock_guard lock(b.mutex);
    expect(b.key_changes.size() == 2 && b.key_changes.back().empty(),
           "the ticket goes when its session ends");
  }
}

void test_a_forward_that_fails_leaves_the_rest_to_the_coordinator() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  Agent& c = agents.add("c");
  agents.unreachable.insert("c");
  const SourceFile file(kBlobBytes);
  const std::vector<BlobRef> blobs{file.source.ref};
  Session head(a);
  Session middle(b);
  Session tail(c);
  const Chain chain(head, middle, tail, blobs);
  expect(chain.head_connected.connected, "the head connects");
  expect(!chain.middle_connected.connected && !chain.middle_connected.reason.empty(),
         "a worker that cannot reach the next says why");

  RelayWaitReport middle_end;
  std::thread middle_wait([&] { middle_end = middle.client().relay_wait({}); });
  TransferStats head_stats;
  head.client().send_blobs({file.source}, head_stats);
  middle_wait.join();
  expect(middle_end.complete, "the middle still receives its copy: " + middle_end.reason);
  // The tail's ticket was never claimed: its wait ends at once, and the
  // coordinator sends it the blob itself.
  const RelayWaitReport tail_end = tail.client().relay_wait({});
  expect(!tail_end.complete, "an unclaimed ticket ends incomplete");
  TransferStats tail_stats;
  tail.client().send_blobs({file.source}, tail_stats);
  expect(tail_stats.bytes_sent == kBlobBytes && c.holds(file.source.ref),
         "the coordinator sends what the relay did not");
}

void test_an_unfed_worker_still_feeds_the_next() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  Agent& c = agents.add("c");
  agents.unreachable.insert("b");
  const SourceFile file(kBlobBytes);
  const std::vector<BlobRef> blobs{file.source.ref};
  Session head(a);
  Session middle(b);
  Session tail(c);
  const Chain chain(head, middle, tail, blobs);
  expect(!chain.head_connected.connected, "the head cannot reach the middle");
  expect(chain.middle_connected.connected, "the middle reaches the tail");
  // The coordinator sends the middle its copy itself; the middle passes it
  // on to the tail as it arrives.
  RelayWaitReport tail_end;
  std::thread tail_wait([&] { tail_end = tail.client().relay_wait({}); });
  TransferStats middle_stats;
  middle.client().send_blobs({file.source}, middle_stats);
  tail_wait.join();
  expect(middle_stats.bytes_sent == kBlobBytes, "the middle is sent its copy directly");
  expect(tail_end.complete && c.holds(file.source.ref),
         "and the tail still receives by relay: " + tail_end.reason);
  // The middle's own BLOB_PUT took its relay's place: its wait ends at once.
  const RelayWaitReport middle_end = middle.client().relay_wait({});
  expect(!middle_end.complete && middle_end.received == 0,
         "a ticket the session fed itself ends incomplete: " + middle_end.reason);
}

void test_a_worker_that_already_holds_the_blob_ends_its_forward() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  Agent& c = agents.add("c");
  agents.unreachable.insert("b");
  const SourceFile file(kBlobBytes);
  const std::vector<BlobRef> blobs{file.source.ref};
  Session head(a);
  Session middle(b);
  Session tail(c);
  const Chain chain(head, middle, tail, blobs);
  expect(!chain.head_connected.connected && chain.middle_connected.connected,
         "the middle is fed by the coordinator and forwards to the tail");
  // The middle comes to hold the blob another way (another build) before
  // its coordinator sends it, so the coordinator sends it nothing.
  Session other(b);
  TransferStats other_stats;
  other.client().send_blobs({file.source}, other_stats);
  TransferStats middle_stats;
  middle.client().send_blobs({file.source}, middle_stats);
  expect(middle_stats.bytes_sent == 0, "a blob the middle holds is not sent");
  // The tail's relay ends at once instead of waiting for the middle's session.
  const RelayWaitReport tail_end = tail.client().relay_wait({});
  expect(!tail_end.complete, "the tail ends incomplete: " + tail_end.reason);
  TransferStats tail_stats;
  tail.client().send_blobs({file.source}, tail_stats);
  expect(tail_stats.bytes_sent == kBlobBytes && c.holds(file.source.ref),
         "and the coordinator sends the tail its copy");
}

void test_a_chain_passes_several_blobs() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  const SourceFile first(kBlobBytes, 7);
  const SourceFile second(3 * kChunkBytes + 5, 11);
  const std::vector<BlobRef> blobs{first.source.ref, second.source.ref};
  Session head(a);
  Session tail(b);
  const remote::PairingKey ticket = make_relay_ticket();
  const RelayAcceptAnswer accepted = tail.client().relay_accept({ticket, blobs});
  expect(head.client().relay_forward({ticket, blobs, accepted.endpoint}).connected,
         "the head connects");
  RelayWaitReport tail_end;
  std::thread tail_wait([&] { tail_end = tail.client().relay_wait({}); });
  // The coordinator confirms each blob with the head before the next: the
  // head keeps passing on the rest.
  TransferStats stats;
  head.client().send_blobs({first.source, second.source}, stats);
  tail_wait.join();
  expect(tail_end.complete && b.holds(first.source.ref) && b.holds(second.source.ref),
         "the tail receives every blob by relay: " + tail_end.reason);
}

void test_a_stalled_next_worker_is_cut_off() {
  Agents agents;
  Agent& b = agents.add("b");
  Agent& c = agents.add("c");
  agents.stalled.insert("c");
  const SourceFile file(kBlobBytes);
  const std::vector<BlobRef> blobs{file.source.ref};
  Session head(b);
  Session tail(c);
  const remote::PairingKey ticket = make_relay_ticket();
  const RelayAcceptAnswer accepted = tail.client().relay_accept({ticket, blobs});
  expect(head.client().relay_forward({ticket, blobs, accepted.endpoint}).connected,
         "the next worker takes the connection");
  // It then reads nothing: the head gives its forward up after the stall
  // limit and still stores its own copy.
  const auto start = std::chrono::steady_clock::now();
  TransferStats stats;
  head.client().send_blobs({file.source}, stats);
  expect(b.holds(file.source.ref), "the head stores its copy");
  expect(std::chrono::steady_clock::now() - start >= kTestRelayStallLimit,
         "after waiting out the stall limit");
}

void test_a_silent_sender_ends_the_relay() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  const std::vector<BlobRef> blobs{SourceFile(kBlobBytes).source.ref};
  Session head(a);
  Session middle(b);
  const remote::PairingKey ticket = make_relay_ticket();
  const RelayAcceptAnswer accepted = middle.client().relay_accept({ticket, blobs});
  expect(head.client().relay_forward({ticket, blobs, accepted.endpoint}).connected,
         "the head connects");
  // The coordinator never feeds the head, which keeps its connection open.
  const RelayWaitReport end = middle.client().relay_wait({});
  expect(!end.complete && end.reason.find("stalled") != std::string::npos,
         "the relay ends incomplete once nothing moved: " + end.reason);
}

void test_a_waiting_worker_is_not_taken_for_a_stalled_one() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  const SourceFile file(kBlobBytes);
  const std::vector<BlobRef> blobs{file.source.ref};
  Session head(a);
  Session middle(b);
  const remote::PairingKey ticket = make_relay_ticket();
  const RelayAcceptAnswer accepted = middle.client().relay_accept({ticket, blobs});
  expect(head.client().relay_forward({ticket, blobs, accepted.endpoint}).connected,
         "the head connects");
  // The coordinator times the middle's session at twice the progress
  // interval, and feeds the head only after twice that: only the regular
  // progress reports keep the middle (its relay waits kTestRelayStallLimit).
  constexpr std::chrono::milliseconds kCoordinatorLimit = 2 * kProgressReportInterval;
  StallGuard stall(kCoordinatorLimit, [&middle] { middle.cut_off(); }, "the worker");
  middle.client().bound_by(&stall);
  // The head is fed only once the timed wait has had its first report, and
  // twice the coordinator's limit after that.
  std::mutex mutex;
  std::condition_variable changed;
  bool waiting = false;
  bool abandoned = false;
  std::thread feed([&] {
    {
      std::unique_lock lock(mutex);
      changed.wait(lock, [&] { return waiting || abandoned; });
      if (abandoned) {
        return;
      }
    }
    std::this_thread::sleep_for(2 * kCoordinatorLimit);
    try {
      TransferStats stats;
      head.client().send_blobs({file.source}, stats);
    } catch (const std::exception&) {
      // The middle's checks below report what did not arrive.
    }
  });
  // However the wait ends, the feed is released, then joined.
  struct ReleaseAndJoin {
    std::mutex& mutex;
    std::condition_variable& changed;
    bool& abandoned;
    std::thread& thread;
    ~ReleaseAndJoin() {
      {
        const std::lock_guard lock(mutex);
        abandoned = true;
      }
      changed.notify_all();
      thread.join();
    }
  } const release{mutex, changed, abandoned, feed};
  const auto start = std::chrono::steady_clock::now();
  const RelayWaitReport end = middle.client().relay_wait([&](std::uint64_t) {
    {
      const std::lock_guard lock(mutex);
      waiting = true;
    }
    changed.notify_all();
  });
  const auto waited = std::chrono::steady_clock::now() - start;
  middle.client().bound_by(nullptr);
  expect(waited > 2 * kCoordinatorLimit, "the timed wait outlasted the coordinator's limit");
  expect(end.complete && b.holds(file.source.ref),
         "the middle receives by relay: " + end.reason);
  expect(!stall.stalled(), "and was never cut off");
}

void test_a_forward_after_the_relay_ended_is_refused() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  Agent& c = agents.add("c");
  const std::vector<BlobRef> blobs{SourceFile(kBlobBytes).source.ref};
  Session head(a);
  Session middle(b);
  Session tail(c);
  const remote::PairingKey to_middle = make_relay_ticket();
  const remote::PairingKey to_tail = make_relay_ticket();
  const RelayAcceptAnswer middle_accepted = middle.client().relay_accept({to_middle, blobs});
  const RelayAcceptAnswer tail_accepted = tail.client().relay_accept({to_tail, blobs});
  expect(head.client().relay_forward({to_middle, blobs, middle_accepted.endpoint}).connected,
         "the head connects");
  // The head's session ends before any blob flows: the relay into the
  // middle ends.
  head.end();
  expect(!middle.client().relay_wait({}).complete, "the middle's relay ended");
  const RelayForwardAnswer late =
      middle.client().relay_forward({to_tail, blobs, tail_accepted.endpoint});
  expect(!late.connected && !late.reason.empty(),
         "a forward set after the relay ended is refused: " + late.reason);
  // Closed at once, so the tail's wait ends now, not with the middle's
  // session.
  const RelayWaitReport tail_end = tail.client().relay_wait({});
  expect(!tail_end.complete, "the tail ends incomplete: " + tail_end.reason);
}

void test_a_released_connection_is_never_cut_off() {
  SourceRelays relays(SourceRelaysOptions{
      .accept_keys = [](const std::vector<remote::PairingKey>&) { return std::uint16_t{1}; },
      .addresses = [] { return std::vector<std::string>{"a"}; },
      .dialer = {}});
  const std::vector<BlobRef> blobs{SourceFile(kChunkBytes).source.ref};
  const std::vector<std::byte> exporter = exporter_for(1);
  int released_cuts = 0;
  int held_cuts = 0;
  const remote::PairingKey released = make_relay_ticket();
  const remote::PairingKey held = make_relay_ticket();
  expect(relays.accept("released", {released, blobs}).accepted &&
             relays.accept("held", {held, blobs}).accepted,
         "both tickets are accepted");
  relays.claim(make_pairing_proof(released, exporter), exporter, [&] { ++released_cuts; })
      ->release_connection();
  (void)relays.claim(make_pairing_proof(held, exporter), exporter, [&] { ++held_cuts; });
  relays.end_session("released");
  relays.end_session("held");
  expect(released_cuts == 0, "a connection that released itself is never touched again");
  expect(held_cuts == 1, "a connection still held is cut off when its session ends");
}

void test_a_relay_cut_off_part_way_ends_incomplete() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  const SourceFile file(kBlobBytes);
  const std::vector<BlobRef> blobs{file.source.ref};
  Session head(a);
  Session middle(b);
  const remote::PairingKey ticket = make_relay_ticket();
  const RelayAcceptAnswer accepted = middle.client().relay_accept({ticket, blobs});
  expect(head.client().relay_forward({ticket, blobs, accepted.endpoint}).connected,
         "the head connects");
  RelayWaitReport middle_end;
  std::thread middle_wait([&] { middle_end = middle.client().relay_wait({}); });
  // The coordinator sends the head one chunk of the blob, then its session
  // ends: the head's forward closes with it.
  std::ifstream source(file.source.file, std::ios::binary);
  std::vector<std::byte> first(kChunkBytes);
  source.read(reinterpret_cast<char*>(first.data()), static_cast<std::streamsize>(kChunkBytes));
  expect(head.client().missing_blobs(blobs) == blobs, "the head lacks the blob");
  head.writer().write(
      make_blob_chunk_frame(BlobChunk{.blob = file.source.ref, .offset = 0}, std::move(first)));
  head.end();
  middle_wait.join();
  expect(!middle_end.complete && !middle_end.reason.empty(),
         "a relay that ends early ends incomplete: " + middle_end.reason);
  expect(!b.holds(file.source.ref), "and stores nothing partial");
  TransferStats stats;
  middle.client().send_blobs({file.source}, stats);
  expect(stats.bytes_sent == kBlobBytes && b.holds(file.source.ref),
         "the coordinator then sends the copy itself");
}

void test_a_ticket_is_proven_and_used_once() {
  Agents agents;
  Agent& a = agents.add("a");
  Agent& b = agents.add("b");
  const std::vector<BlobRef> blobs{SourceFile(kBlobBytes).source.ref};
  Session head(a);
  Session middle(b);
  const remote::PairingKey ticket = make_relay_ticket();
  const RelayAcceptAnswer accepted = middle.client().relay_accept({ticket, blobs});
  agents.forged_exporter = true;
  const RelayForwardAnswer forged = head.client().relay_forward({ticket, blobs, accepted.endpoint});
  expect(!forged.connected && forged.reason.find("does not verify") != std::string::npos,
         "a proof for another connection is refused: " + forged.reason);
  agents.forged_exporter = false;
  Session other_head(a);
  expect(other_head.client().relay_forward({ticket, blobs, accepted.endpoint}).connected,
         "the ticket's proof is accepted");
  Session third_head(a);
  const RelayForwardAnswer again =
      third_head.client().relay_forward({ticket, blobs, accepted.endpoint});
  expect(!again.connected && again.reason.find("already used") != std::string::npos,
         "a ticket admits one connection: " + again.reason);
  const remote::PairingKey stranger = make_relay_ticket();
  const RelayForwardAnswer unknown =
      third_head.client().relay_forward({stranger, blobs, accepted.endpoint});
  expect(!unknown.connected && unknown.reason.find("not held") != std::string::npos,
         "a ticket the worker does not hold is refused: " + unknown.reason);
}

void test_only_a_proven_session_takes_part() {
  Agents agents;
  Agent& a = agents.add("a");
  Session unproven(a, "");
  expect_worker_error(WorkerErrorCode::protocol,
                      [&] {
                        (void)unproven.client().relay_accept(
                            {make_relay_ticket(), {SourceFile(kChunkBytes).source.ref}});
                      },
                      "an unproven session cannot accept a ticket");
  Session proven(a);
  expect_worker_error(WorkerErrorCode::protocol,
                      [&] { (void)proven.client().relay_wait({}); },
                      "RELAY_WAIT needs an accepted ticket");
}

void test_a_listener_that_cannot_take_the_ticket_refuses_it() {
  Agents agents;
  Agent& a = agents.add("a");
  a.refuse_keys = true;
  Session session(a);
  const RelayAcceptAnswer answer =
      session.client().relay_accept({make_relay_ticket(), {SourceFile(kChunkBytes).source.ref}});
  expect(!answer.accepted && !answer.reason.empty(), "not accepted, with why: " + answer.reason);
  expect(a.core->relays().ticket_count() == 0, "and no ticket is held");
}

}  // namespace

int main() {
  std::signal(SIGPIPE, SIG_IGN);
  return run_tests(
      "svp-exec-worker-source-relay-tests",
      {
          {"messages round trip", test_messages_round_trip},
          {"relay needs protocol 1.3", test_relay_needs_protocol_1_3},
          {"a chain delivers every copy", test_a_chain_delivers_every_copy},
          {"a forward that fails leaves the rest to the coordinator",
           test_a_forward_that_fails_leaves_the_rest_to_the_coordinator},
          {"an unfed worker still feeds the next", test_an_unfed_worker_still_feeds_the_next},
          {"a relay cut off part way ends incomplete",
           test_a_relay_cut_off_part_way_ends_incomplete},
          {"a ticket is proven and used once", test_a_ticket_is_proven_and_used_once},
          {"only a proven session takes part", test_only_a_proven_session_takes_part},
          {"a listener that cannot take the ticket refuses it",
           test_a_listener_that_cannot_take_the_ticket_refuses_it},
          {"a worker that already holds the blob ends its forward",
           test_a_worker_that_already_holds_the_blob_ends_its_forward},
          {"a forward after the relay ended is refused",
           test_a_forward_after_the_relay_ended_is_refused},
          {"a released connection is never cut off", test_a_released_connection_is_never_cut_off},
          {"a chain passes several blobs", test_a_chain_passes_several_blobs},
          {"a stalled next worker is cut off", test_a_stalled_next_worker_is_cut_off},
          {"a silent sender ends the relay", test_a_silent_sender_ends_the_relay},
          {"a waiting worker is not taken for a stalled one",
           test_a_waiting_worker_is_not_taken_for_a_stalled_one},
      });
}
