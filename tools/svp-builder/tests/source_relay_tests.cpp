// A distributed build's source relay (workers/source_relay.hpp), each member
// supplying its own worker on its own thread as PairedWorkerFleet does,
// against real worker sessions in this process (relay_test_agents.hpp).

#include "workers/source_relay.hpp"

#include "relay_test_agents.hpp"

#include <csignal>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace {

using namespace svp::exec;
using namespace svp::exec::worker;
using namespace svp::exec::worker::test;
using svp::builder::workers::RelayPart;
using svp::builder::workers::SourceRelay;
using svp::builder::workers::SourceRelaySeat;

// How one member is set up, and what its supply did.
struct Member {
  // Takes no part: its supply fails before its session is ready.
  bool never_arrives = false;
  // The protocol its worker reports (an older worker sends 1.2).
  std::optional<ProtocolVersion> protocol;
  // Its worker holds the blob before the build.
  bool holds_already = false;
  RelayPart part;
  TransferStats stats;
  bool holds = false;
};

struct Outcome {
  std::vector<Member> members;
  std::vector<std::string> log;
};

// Supplies `members.size()` workers through one relay, each on its own
// thread: HELLO, its part, then the blobs the relay did not deliver.
Outcome supply(std::vector<Member> members,
               const std::function<void(Agents&, std::vector<Agent*>&)>& adjust = {}) {
  Agents agents;
  std::vector<Agent*> workers;
  for (std::size_t index = 0; index < members.size(); ++index) {
    workers.push_back(&agents.add("w" + std::to_string(index)));
  }
  if (adjust) {
    adjust(agents, workers);
  }
  const SourceFile file(kBlobBytes);
  Outcome outcome;
  std::mutex log_mutex;
  SourceRelay relay(members.size(), {file.source.ref}, [&](const std::string& line) {
    const std::lock_guard lock(log_mutex);
    outcome.log.push_back(line);
  });
  std::vector<std::thread> threads;
  for (std::size_t index = 0; index < members.size(); ++index) {
    threads.emplace_back([&, index] {
      Member& member = members[index];
      SourceRelaySeat seat(&relay, index, {});
      if (member.never_arrives) {
        return;
      }
      Session session(*workers[index]);
      if (member.holds_already) {
        TransferStats ignored;
        session.client().send_blobs({file.source}, ignored);
      }
      WorkerHelloAck ack = session.ack();
      if (member.protocol) {
        ack.protocol = *member.protocol;
      }
      member.part = seat.take_part(session.client(), ack);
      session.client().send_blobs({file.source}, member.stats);
      member.holds = workers[index]->holds(file.source.ref);
    });
  }
  for (std::thread& thread : threads) {
    thread.join();
  }
  outcome.members = std::move(members);
  return outcome;
}

bool relayed(const Member& member) {
  return member.holds && member.stats.bytes_sent == 0 && member.part.bytes_relayed == kBlobBytes;
}

bool sent_directly(const Member& member) {
  return member.holds && member.stats.bytes_sent == kBlobBytes && member.part.bytes_relayed == 0;
}

void test_this_mac_sends_the_source_once() {
  const Outcome outcome = supply(std::vector<Member>(4));
  expect(sent_directly(outcome.members[0]), "the first worker is sent the source");
  for (std::size_t index = 1; index < 4; ++index) {
    expect(relayed(outcome.members[index]),
           "worker " + std::to_string(index) + " receives it by relay: " +
               outcome.members[index].part.note);
    expect(outcome.members[index].part.note.empty(), "with nothing to report");
  }
  expect(outcome.log.size() == 1 && outcome.log.front().find("4 workers") != std::string::npos,
         "the chain is reported once");
}

void test_a_member_that_never_arrives_is_not_waited_for() {
  std::vector<Member> members(4);
  members[2].never_arrives = true;
  const Outcome outcome = supply(std::move(members));
  expect(sent_directly(outcome.members[0]), "the first worker is sent the source");
  expect(relayed(outcome.members[1]) && relayed(outcome.members[3]),
         "the others relay around the missing one");
}

void test_an_older_worker_is_sent_its_copy() {
  std::vector<Member> members(3);
  members[1].protocol = ProtocolVersion{.major = 1, .minor = 2};
  const Outcome outcome = supply(std::move(members));
  expect(sent_directly(outcome.members[1]), "a 1.2 worker is sent its copy directly");
  expect(sent_directly(outcome.members[0]) && relayed(outcome.members[2]),
         "the chain is the others");
}

void test_a_worker_holding_the_source_takes_no_part() {
  std::vector<Member> members(3);
  members[0].holds_already = true;
  const Outcome outcome = supply(std::move(members));
  expect(outcome.members[0].holds && outcome.members[0].stats.bytes_sent == 0,
         "a worker that holds the source is sent nothing");
  expect(sent_directly(outcome.members[1]) && relayed(outcome.members[2]),
         "the chain is the workers that lack it");
}

void test_one_worker_is_no_chain() {
  std::vector<Member> members(2);
  members[1].protocol = ProtocolVersion{.major = 1, .minor = 2};
  const Outcome outcome = supply(std::move(members));
  expect(sent_directly(outcome.members[0]) && sent_directly(outcome.members[1]),
         "without two relay workers every copy is sent directly");
  expect(outcome.log.empty(), "and no chain is reported");
}

void test_a_refused_ticket_sends_that_worker_directly() {
  const Outcome outcome =
      supply(std::vector<Member>(3),
             [](Agents&, std::vector<Agent*>& workers) { workers[1]->refuse_keys = true; });
  expect(sent_directly(outcome.members[1]), "the worker that refused is sent directly");
  expect(outcome.members[1].part.note.find("sent directly") != std::string::npos,
         "and says why: " + outcome.members[1].part.note);
  expect(relayed(outcome.members[2]), "and still passes the source on to the next");
}

void test_an_unreachable_worker_is_sent_directly() {
  const Outcome outcome =
      supply(std::vector<Member>(3), [](Agents& agents, std::vector<Agent*>&) {
        // The dialer cannot reach the last worker's address.
        agents.unreachable.insert("w2");
      });
  expect(relayed(outcome.members[1]), "the reachable worker relays");
  expect(sent_directly(outcome.members[2]), "an unreachable one is sent its copy directly");
  expect(!outcome.members[2].part.note.empty(), "and says why");
}

}  // namespace

int main() {
  std::signal(SIGPIPE, SIG_IGN);
  return run_tests(
      "svp-builder-source-relay-tests",
      {
          {"this Mac sends the source once", test_this_mac_sends_the_source_once},
          {"a member that never arrives is not waited for",
           test_a_member_that_never_arrives_is_not_waited_for},
          {"an older worker is sent its copy", test_an_older_worker_is_sent_its_copy},
          {"a worker holding the source takes no part",
           test_a_worker_holding_the_source_takes_no_part},
          {"one worker is no chain", test_one_worker_is_no_chain},
          {"a refused ticket sends that worker directly",
           test_a_refused_ticket_sends_that_worker_directly},
          {"an unreachable worker is sent directly", test_an_unreachable_worker_is_sent_directly},
      });
}
