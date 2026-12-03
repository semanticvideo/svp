// Every pairing on one listener (pairings_server.hpp): many pairings served
// by one TLS-PSK listener and one Bonjour instance of the worker's own; the
// session's pairing decided only by a HELLO proof that verifies; pairings
// added and removed while serving; coordinators that predate worker ids
// finding the worker by pairing id; and the worker id book that lets new
// coordinators find it by worker id.

#include "svp/exec/remote/remote_connector.hpp"
#include "svp/exec/remote/remote_error.hpp"
#include "svp/exec/remote/transport_policy.hpp"
#include "svp/exec/worker/fleet_crypto.hpp"
#include "svp/exec/worker/fleet_keys.hpp"
#include "svp/exec/worker/pairing_proof.hpp"
#include "svp/exec/worker/pairings_server.hpp"
#include "svp/exec/worker/relay_messages.hpp"
#include "svp/exec/worker/worker_error.hpp"
#include "svp/exec/worker/worker_id_book.hpp"
#include "svp/exec/worker/worker_identity.hpp"
#include "network_test_support.hpp"
#include "worker_test_support.hpp"

#include <sys/stat.h>
#include <atomic>
#include <future>
#include <set>
#include <thread>
#include <vector>

namespace {

using namespace svp::exec::worker;
using namespace svp::exec::worker::test;
namespace remote = svp::exec::remote;
namespace fs = std::filesystem;

// Bonjour registration of a few instances: three probes 250 ms apart and an
// announcement each (RFC 6762 §8), with margin for a busy network.
constexpr std::chrono::seconds kRegistrationWait{20};

remote::PairingKey random_key() {
  return remote::PairingKey{.pairing_id = random_fleet_identifier("svpw-"),
                            .secret = secure_random_bytes(remote::kMinPairingSecretBytes)};
}

CoordinatorHello sample_hello() {
  CoordinatorHello hello;
  hello.host = detect_host_facts();
  hello.thread_plan = nlohmann::json::object();
  return hello;
}

// Worker side: answers HELLO with the coordinator the resolver decided (or
// the refusal) in an ERROR-typed frame's message, then runs `in_session`,
// and, when `at_end` is set, waits for the connection to end and runs it.
// Both are set before any session starts.
struct Harness {
  std::string worker_id = random_fleet_identifier(kWorkerIdPrefix);
  std::atomic<bool> fail_listener_change{false};
  std::mutex mutex;
  std::vector<std::string> resolved;
  std::function<void()> in_session;
  std::function<void()> at_end;
  PairingsServer server{PairingsServerOptions{
      .worker_id = worker_id,
      .serve =
          [this](remote::RemoteStream& stream, const remote::RemoteSessionInfo&,
                 const CoordinatorResolver& resolve) {
            svp::exec::StreamFrameReader reader(stream);
            svp::exec::StreamFrameWriter writer(stream);
            const std::optional<svp::exec::Frame> frame = reader.read();
            if (!frame) {
              return;
            }
            std::string answer;
            try {
              answer = "coordinator=" + resolve(hello_from_frame(*frame));
            } catch (const WorkerError& error) {
              answer = std::string("refused: ") + error.what();
            }
            {
              const std::lock_guard lock(mutex);
              resolved.push_back(answer);
            }
            writer.write(svp::exec::Frame{.type = svp::exec::MessageType::error,
                                          .body = {{"message", answer}},
                                          .payloads = {}});
            if (in_session) {
              in_session();
            }
            if (at_end) {
              try {
                while (reader.read()) {
                }
              } catch (const std::exception&) {
              }
              at_end();
            }
          },
      .log = {},
      .advertise_each_pairing = true,
      // Unique per run, so parallel runs never rename each other.
      .service_name = worker_id,
      .transport = {},
      .before_listener_change =
          [this] {
            if (fail_listener_change) {
              throw remote::RemoteTransportError(remote::RemoteErrorCode::listener_failed,
                                                 "the port could not be bound (test)");
            }
          }}};
};

// Coordinator side: connects (by worker id when given) and sends HELLO with
// the given proof; returns the worker's answer.
std::string session(const remote::PairingKey& key, const std::string& worker_id,
                    std::optional<PairingProof> proof_override = std::nullopt,
                    bool send_proof = true) {
  remote::RemoteConnector connector(
      remote::RemoteConnectorOptions{.pairing = key, .worker_id = worker_id});
  remote::RemoteConnection connection = connector.connect();
  svp::exec::StreamFrameReader reader(*connection.stream);
  svp::exec::StreamFrameWriter stream_writer(*connection.stream);
  std::optional<PairingProof> proof =
      send_proof ? (proof_override ? proof_override : prove_pairing(*connection.stream, key))
                 : std::nullopt;
  ProvingFrameWriter writer(stream_writer, proof);
  writer.write(make_hello_frame(sample_hello()));
  const std::optional<svp::exec::Frame> answer = reader.read();
  return answer ? answer->body.value("message", std::string()) : std::string("no answer");
}

template <typename Function>
void expect_transport_error(remote::RemoteErrorCode code, Function&& function,
                            std::string_view what) {
  try {
    function();
  } catch (const remote::RemoteTransportError& error) {
    expect(error.code() == code, std::string(what) + ": " + error.what());
    return;
  }
  throw std::runtime_error(std::string(what) + ": no RemoteTransportError");
}

void test_many_pairings_one_listener() {
  Harness harness;
  std::vector<remote::PairingKey> keys;
  for (int index = 0; index < 12; ++index) {
    keys.push_back(random_key());
  }
  harness.server.set_pairings(keys);
  expect(harness.server.pairing_count() == keys.size(), "every pairing is served");
  const std::uint16_t port = harness.server.port();
  expect(port != 0, "one listener");
  expect(harness.server.advertised_instances().size() == keys.size() + 1,
         "the worker's own instance plus one per pairing for older coordinators");
  expect(harness.server.wait_advertised(kRegistrationWait), "every instance registered");

  // New coordinators: by worker id, each proving its own pairing.
  for (const remote::PairingKey& key : {keys.front(), keys[5], keys.back()}) {
    expect_equal(session(key, harness.worker_id), "coordinator=" + key.pairing_id,
                 "a proven session serves its own pairing");
  }
  // Coordinators that find the worker by pairing id, proving it.
  expect_equal(session(keys[7], {}), "coordinator=" + keys[7].pairing_id,
               "a coordinator finds the worker by pairing id");
  // A HELLO that proves no pairing is refused: the listener may hold relay
  // tickets, which must never open a coordinator session.
  const std::string unproven = session(keys[7], {}, std::nullopt, /*send_proof=*/false);
  expect(unproven.starts_with("refused:"), "a HELLO without a proof is refused: " + unproven);
  expect(harness.server.port() == port, "all of it on the one port");
}

void test_a_fixed_port() {
  const std::uint16_t port = svp::exec::test::free_tcp_port();
  const std::string worker_id = random_fleet_identifier(kWorkerIdPrefix);
  PairingsServer server{PairingsServerOptions{
      .worker_id = worker_id,
      .serve = [](remote::RemoteStream&, const remote::RemoteSessionInfo&,
                  const CoordinatorResolver&) {},
      .log = {},
      .advertise_each_pairing = false,
      .service_name = worker_id,
      .transport = {},
      .port = port}};
  server.set_pairings({random_key()});
  expect(server.port() == port, "listens on the port it was given");
  server.set_pairings({random_key(), random_key()});
  expect(server.port() == port, "and keeps it when the pairings change");
}

void test_proofs_cannot_be_forged() {
  Harness harness;
  const remote::PairingKey a = random_key();
  const remote::PairingKey b = random_key();
  harness.server.set_pairings({a, b});
  // A coordinator holding pairing A claims pairing B.
  const PairingProof claim{.pairing_id = b.pairing_id,
                           .proof = std::string(2 * kPairingProofExporterBytes, '0')};
  const std::string forged = session(a, harness.worker_id, claim);
  expect(forged.starts_with("refused:"), "a proof that does not verify is refused: " + forged);
  // A proof made for another connection (replayed) does not verify either.
  const std::vector<std::byte> other_connection(kPairingProofExporterBytes, std::byte{7});
  const std::string replayed =
      session(a, harness.worker_id, make_pairing_proof(a, other_connection));
  expect(replayed.starts_with("refused:"), "a replayed proof is refused: " + replayed);
  // A pairing the worker does not serve.
  const remote::PairingKey stranger = random_key();
  const PairingProof unknown{.pairing_id = stranger.pairing_id, .proof = claim.proof};
  expect(session(a, harness.worker_id, unknown).starts_with("refused:"),
         "a pairing the worker does not serve is refused");
}

// A connection holding `ticket` to this Mac's `port`, sending HELLO that
// proves the ticket as if it were a pairing when `prove_ticket`, else no
// proof; returns the worker's answer.
std::string ticket_session(const remote::PairingKey& ticket, std::uint16_t port,
                           bool prove_ticket) {
  remote::RemoteConnector connector(remote::RemoteConnectorOptions{
      .pairing = ticket,
      .worker_id = {},
      .routes = {},
      .transport = {},
      .addresses = {},
      .endpoints = remote::KnownEndpoints{.addresses = {"127.0.0.1"}, .port = port}});
  remote::RemoteConnection connection = connector.connect();
  svp::exec::StreamFrameReader reader(*connection.stream);
  svp::exec::StreamFrameWriter stream_writer(*connection.stream);
  ProvingFrameWriter writer(stream_writer, prove_ticket
                                               ? prove_pairing(*connection.stream, ticket)
                                               : std::nullopt);
  writer.write(make_hello_frame(sample_hello()));
  const std::optional<svp::exec::Frame> answer = reader.read();
  return answer ? answer->body.value("message", std::string()) : std::string("no answer");
}

void test_relay_tickets_share_the_listener() {
  Harness harness;
  const remote::PairingKey pairing = random_key();
  harness.server.set_pairings({pairing});
  const std::uint16_t port = harness.server.port();
  const remote::PairingKey ticket = make_relay_ticket();
  expect(harness.server.set_relay_keys({ticket}) == port,
         "a relay ticket is accepted on the session port");
  const std::string unproven = ticket_session(ticket, port, false);
  expect(unproven.starts_with("refused:"),
         "a ticket's connection cannot open a coordinator session: " + unproven);
  const std::string as_pairing = ticket_session(ticket, port, true);
  expect(as_pairing.starts_with("refused:"),
         "nor can it prove the ticket as a pairing: " + as_pairing);
  expect_equal(session(pairing, harness.worker_id), "coordinator=" + pairing.pairing_id,
               "pairings are served beside the ticket");
  harness.server.set_pairings({pairing, random_key()});
  expect(ticket_session(ticket, port, false).starts_with("refused:"),
         "a pairing change keeps the tickets");
  expect(harness.server.set_relay_keys({}) == port, "the ticket goes");
  expect_transport_error(remote::RemoteErrorCode::authentication_failed,
                         [&] { (void)ticket_session(ticket, port, false); },
                         "a ticket no longer held fails TLS");
  expect_equal(session(pairing, harness.worker_id), "coordinator=" + pairing.pairing_id,
               "and the pairing is still served");
}

// The listener's tickets as a session changes them (source_relays.hpp):
// the error code of a change that failed, or "changed".
std::string change_tickets(PairingsServer& server, const std::vector<remote::PairingKey>& tickets) {
  try {
    (void)server.set_relay_keys(tickets);
    return "changed";
  } catch (const remote::RemoteTransportError& error) {
    return std::string(remote::remote_error_code_name(error.code())) + ": " + error.what();
  } catch (const std::exception& error) {
    return std::string("unexpected: ") + error.what();
  }
}

void test_stopping_while_a_session_ends_with_a_ticket() {
  // Before the harness, so its listener stops before what its callbacks use
  // goes away, however the test ends.
  std::promise<std::string> ended;
  Harness harness;
  const remote::PairingKey pairing = random_key();
  harness.server.set_pairings({pairing});
  const std::uint16_t port = harness.server.port();
  (void)harness.server.set_relay_keys({make_relay_ticket()});
  harness.at_end = [&] { ended.set_value(change_tickets(harness.server, {})); };
  // A coordinator session that stays open until the worker stops.
  remote::RemoteConnector connector(remote::RemoteConnectorOptions{
      .pairing = pairing,
      .worker_id = {},
      .routes = {},
      .transport = {},
      .addresses = {},
      .endpoints = remote::KnownEndpoints{.addresses = {"127.0.0.1"}, .port = port}});
  remote::RemoteConnection connection = connector.connect();
  svp::exec::StreamFrameReader reader(*connection.stream);
  svp::exec::StreamFrameWriter stream_writer(*connection.stream);
  ProvingFrameWriter writer(stream_writer, prove_pairing(*connection.stream, pairing));
  writer.write(make_hello_frame(sample_hello()));
  expect(reader.read().has_value(), "the session is answered");
  // The session, cut off by stop, changes the tickets as it ends; stop waits
  // for it, so the change must not wait for stop.
  harness.server.stop();
  const std::string change = ended.get_future().get();
  expect(change.starts_with("listener_failed"),
         "a ticket change while stopping fails at once: " + change);
  expect(harness.server.port() == 0, "nothing listens after stop");
}

void test_a_failed_ticket_change_in_a_session_is_rebuilt() {
  // Before the harness, so its listener stops before what its callbacks use
  // goes away, however the test ends.
  std::promise<std::string> changed;
  std::atomic<bool> first{true};
  Harness harness;
  const remote::PairingKey pairing = random_key();
  harness.server.set_pairings({pairing});
  const remote::PairingKey ticket = make_relay_ticket();
  harness.in_session = [&] {
    if (!first.exchange(false)) {
      return;
    }
    harness.fail_listener_change = true;
    changed.set_value(change_tickets(harness.server, {ticket}));
  };
  expect_equal(session(pairing, harness.worker_id), "coordinator=" + pairing.pairing_id,
               "the session is served");
  const std::string change = changed.get_future().get();
  expect(change.starts_with("listener_failed"),
         "the change fails on the session's own thread: " + change);
  expect(harness.server.port() == 0, "nothing listens after the failure");
  harness.fail_listener_change = false;
  harness.server.set_pairings({pairing});
  const std::uint16_t port = harness.server.port();
  expect(port != 0, "the next rescan builds the listener again");
  expect_equal(session(pairing, harness.worker_id), "coordinator=" + pairing.pairing_id,
               "and serves the pairing");
  expect_transport_error(remote::RemoteErrorCode::authentication_failed,
                         [&] { (void)ticket_session(ticket, port, false); },
                         "a ticket whose change failed is not accepted");
}

void test_pairings_change_while_serving() {
  Harness harness;
  const remote::PairingKey first = random_key();
  const remote::PairingKey added = random_key();
  harness.server.set_pairings({first});
  const std::uint16_t port = harness.server.port();
  expect_equal(session(first, harness.worker_id), "coordinator=" + first.pairing_id,
               "the first pairing");

  harness.server.set_pairings({first, added});
  expect(harness.server.port() == port, "the same port after a pairing was added");
  expect(harness.server.advertised_instances().size() == 3, "an instance for the new pairing");
  expect_equal(session(added, harness.worker_id), "coordinator=" + added.pairing_id,
               "a pairing added while serving works at once");
  expect(harness.server.wait_advertised(kRegistrationWait), "its instance registered");
  expect_equal(session(added, {}), "coordinator=" + added.pairing_id,
               "and coordinators find it by its pairing id");

  harness.server.set_pairings({added});
  expect(harness.server.advertised_instances().size() == 2, "the removed pairing's instance goes");
  expect_transport_error(remote::RemoteErrorCode::authentication_failed,
                         [&] { (void)session(first, harness.worker_id); },
                         "a removed pairing is refused");
  expect_equal(session(added, harness.worker_id), "coordinator=" + added.pairing_id,
               "the remaining pairing still works");

  harness.server.set_pairings({});
  expect(harness.server.port() == 0 && harness.server.advertised_instances().empty(),
         "no pairing: neither listening nor advertising");
}

void test_a_failed_listener_change_is_rebuilt() {
  Harness harness;
  const remote::PairingKey first = random_key();
  const remote::PairingKey added = random_key();
  harness.server.set_pairings({first});
  harness.fail_listener_change = true;
  expect_transport_error(remote::RemoteErrorCode::listener_failed,
                         [&] { harness.server.set_pairings({first, added}); },
                         "the replacement fails");
  expect(harness.server.port() == 0, "nothing listens after the failure");
  expect(harness.server.pairing_count() == 1, "the keys it had are restored");
  harness.fail_listener_change = false;
  harness.server.set_pairings({first, added});
  expect(harness.server.port() != 0 && harness.server.pairing_count() == 2,
         "the next rescan builds the listener again");
  expect_equal(session(added, harness.worker_id), "coordinator=" + added.pairing_id,
               "and serves every pairing");
}

void test_worker_identity_and_book() {
  TemporaryDirectory scratch("svp-worker-identity");
  const WorkerLayout layout{.root = scratch.path / "Worker"};
  create_worker_layout(layout);
  const std::string id = load_or_create_worker_id(layout);
  expect(is_fleet_identifier(id, kWorkerIdPrefix), "worker id form: " + id);
  expect_equal(load_or_create_worker_id(layout), id, "the id is kept");

  const PairingDirectory store(scratch.path / "Pairings");
  CoordinatorPairingRecord record;
  record.key = random_key();
  record.created_at = "2026-10-03T00:00:00Z";
  record.runtime_id = svp::exec::blake3_digest(std::string_view("runtime"));
  record.worker.ssh_target = "w@host";
  store.write(record.key.pairing_id, encode_coordinator_pairing(record));

  WorkerIdBook book(store);
  expect(book.worker_id_of(record.key.pairing_id).empty(), "an old record has no worker id");
  book.learn(record.key.pairing_id, id);
  expect_equal(book.worker_id_of(record.key.pairing_id), id, "learned");
  const CoordinatorPairingRecord stored =
      decode_coordinator_pairing(*store.read(record.key.pairing_id));
  expect_equal(stored.worker.worker_id, id, "and written to the pairing record");
  expect_equal(stored.worker.ssh_target, std::string("w@host"), "the rest of the record is kept");
  expect_equal(WorkerIdBook(store).worker_id_of(record.key.pairing_id), id,
               "a later process reads it from the record");
}

void test_address_hints_are_kept_beside_the_records() {
  TemporaryDirectory scratch("svp-address-book");
  const PairingDirectory store(scratch.path / "Pairings");
  constexpr int kPairings = 4;
  std::vector<CoordinatorPairingRecord> records;
  for (int index = 0; index < kPairings; ++index) {
    CoordinatorPairingRecord record;
    record.key = random_key();
    record.created_at = "2026-10-03T00:00:00Z";
    record.runtime_id = svp::exec::blake3_digest(std::string_view("runtime"));
    record.worker.ssh_target = "w" + std::to_string(index) + "@host";
    store.write(record.key.pairing_id, encode_coordinator_pairing(record));
    records.push_back(record);
  }
  const auto address_of = [](int index) {
    return "10.0.0." + std::to_string(index + 1) + " port 7461";
  };
  const PairingDirectory hints(scratch.path / "PeerAddresses");

  // Connects to every pairing at once (workers list does that) learn their
  // addresses and worker ids together; no change is lost to another.
  WorkerIdBook book(store);
  expect(book.last_address_of(records[0].key.pairing_id).empty(), "no address yet");
  std::vector<std::thread> connects;
  for (int index = 0; index < kPairings; ++index) {
    connects.emplace_back([&, index] {
      const std::string& pairing_id = records[static_cast<std::size_t>(index)].key.pairing_id;
      for (int round = 0; round < 20; ++round) {
        book.learn_address(pairing_id, address_of(index));
        book.learn(pairing_id, "svpn-" + std::to_string(index));
      }
    });
  }
  for (std::thread& connect : connects) {
    connect.join();
  }
  for (int index = 0; index < kPairings; ++index) {
    const CoordinatorPairingRecord& original = records[static_cast<std::size_t>(index)];
    // The pairing record changed only by its worker id: the address is not in it.
    CoordinatorPairingRecord expected = original;
    expected.worker.worker_id = "svpn-" + std::to_string(index);
    expect_equal(*store.read(original.key.pairing_id), encode_coordinator_pairing(expected),
                 "a pairing record is byte-identical but for the worker id");
    expect_equal(*hints.read(original.key.pairing_id),
                 original.key.pairing_id + " " + address_of(index), "the hint has its own file");
  }

  // A later process reads them; the others' addresses exclude this pairing's.
  WorkerIdBook later(store);
  expect_equal(later.last_address_of(records[2].key.pairing_id), address_of(2), "read back");
  const std::set<std::string> others = later.addresses_other_than(records[0].key.pairing_id);
  expect(others.size() == kPairings - 1 && !others.contains(address_of(0)) &&
             others.contains(address_of(3)),
         "the other pairings' addresses");

  // Learning the same address again writes nothing; a new one replaces it.
  // A write replaces the file (a new inode), so an unchanged inode shows
  // that nothing was written, even the same bytes.
  const auto inode_of_hint = [&] {
    struct stat info {};
    expect(::stat(hints.file_for(records[1].key.pairing_id).c_str(), &info) == 0, "hint exists");
    return info.st_ino;
  };
  const std::string before = *hints.read(records[1].key.pairing_id);
  const ino_t inode_before = inode_of_hint();
  later.learn_address(records[1].key.pairing_id, address_of(1));
  expect(*hints.read(records[1].key.pairing_id) == before && inode_of_hint() == inode_before,
         "no rewrite without a change");
  later.learn_address(records[1].key.pairing_id, "10.9.9.9 port 7461");
  expect_equal(*hints.read(records[1].key.pairing_id),
               records[1].key.pairing_id + " 10.9.9.9 port 7461", "the new address replaced the old");
  expect_equal(WorkerIdBook(store).last_address_of(records[1].key.pairing_id), "10.9.9.9 port 7461",
               "and a later process reads it");

  // Removing the pairing removes its hint; a missing one is fine.
  forget_peer_address(store, records[1].key.pairing_id);
  expect(!hints.read(records[1].key.pairing_id), "the hint is gone with the pairing");
  forget_peer_address(store, records[1].key.pairing_id);
  expect(!WorkerIdBook(store).last_address_of(records[1].key.pairing_id).size(), "and not read back");

  // A pairing without a record is remembered for this process only.
  later.learn_address("svpw-no-record", "10.8.8.8 port 7461");
  expect_equal(later.last_address_of("svpw-no-record"), "10.8.8.8 port 7461", "in memory");
  expect(!hints.read("svpw-no-record"), "and no hint file was made");
}

}  // namespace

int main() {
  return run_tests("svp-exec-worker-pairings-server-tests",
                   {
                       {"many pairings, one listener", test_many_pairings_one_listener},
                       {"a fixed port", test_a_fixed_port},
                       {"proofs cannot be forged", test_proofs_cannot_be_forged},
                       {"pairings change while serving", test_pairings_change_while_serving},
                       {"relay tickets share the listener", test_relay_tickets_share_the_listener},
                       {"stopping while a session ends with a ticket",
                        test_stopping_while_a_session_ends_with_a_ticket},
                       {"a failed ticket change in a session is rebuilt",
                        test_a_failed_ticket_change_in_a_session_is_rebuilt},
                       {"a failed listener change is rebuilt", test_a_failed_listener_change_is_rebuilt},
                       {"worker identity and book", test_worker_identity_and_book},
                       {"address hints are kept beside the records",
                        test_address_hints_are_kept_beside_the_records},
                   });
}
