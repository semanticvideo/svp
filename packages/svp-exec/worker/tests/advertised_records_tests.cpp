// The records a worker advertises (advertised_records.hpp), which
// `worker records` prints: built by the functions the advertisers
// use, equal to what they publish, and free of key material.

#include "svp/exec/remote/static_peers.hpp"
#include "svp/exec/worker/advertised_records.hpp"
#include "svp/exec/worker/fleet_crypto.hpp"
#include "svp/exec/worker/fleet_join.hpp"
#include "svp/exec/worker/fleet_keys.hpp"
#include "svp/exec/worker/fleet_store.hpp"
#include "svp/exec/worker/worker_identity.hpp"
#include "worker_test_support.hpp"

namespace {

using namespace svp::exec::worker;
using namespace svp::exec::worker::test;
namespace remote = svp::exec::remote;

constexpr std::uint64_t kNow = 1'790'000'000;

std::string hex_of(const std::vector<std::byte>& bytes) {
  static constexpr char digits[] = "0123456789abcdef";
  std::string text;
  for (const std::byte byte : bytes) {
    text += digits[std::to_integer<unsigned>(byte) >> 4];
    text += digits[std::to_integer<unsigned>(byte) & 15];
  }
  return text;
}

WorkerJoinCredential make_credential(const FleetSecret& fleet) {
  return new_worker_join_credential(issue_worker_token(fleet, kNow, std::chrono::hours(24)));
}

void test_records_equal_the_advertisements() {
  TemporaryDirectory scratch("svp-advertised-records");
  const WorkerLayout layout{.root = scratch.path / "Worker"};
  create_worker_layout(layout);
  expect_worker_error(WorkerErrorCode::configuration,
                      [&] { (void)current_advertisements(layout, 7461, 7462); },
                      "a root the agent never ran in");

  const std::string worker_id = load_or_create_worker_id(layout);
  std::vector<remote::ServiceAdvertisement> records = current_advertisements(layout, 7461, 7462);
  expect(records.size() == 1 && records[0].txt == worker_advertisement("", worker_id, 7461).txt,
         "without a join credential: the worker's instance only");
  expect_equal(advertisement_line("192.0.2.7", records[0]),
               "192.0.2.7 port=7461 worker=" + worker_id, "a peers-file line");

  const FleetSecret fleet = generate_fleet_secret();
  const WorkerJoinCredential credential = make_credential(fleet);
  save_worker_join_credential(layout, credential);
  records = current_advertisements(layout, 7461, 9000);
  const remote::ServiceAdvertisement join = join_advertisement(credential, worker_id, 9000);
  expect(records.size() == 2 && records[0].port == 7461 && records[1].name == join.name &&
             records[1].port == join.port && records[1].txt == join.txt,
         "with a join credential: the join instance the agent advertises, on the given port");

  // The peers-file parser reads back exactly the records.
  const std::vector<remote::StaticPeer> peers = remote::parse_static_peers(
      advertisement_line("192.0.2.7", records[0]) + "\n" +
          advertisement_line("192.0.2.7", records[1]) + "\n",
      "test");
  expect(peers.size() == 2 && peers[0].txt == records[0].txt && peers[1].txt == records[1].txt,
         "the peers-file parser reads the lines back as the records");

  // A member advertises `join=member`, whatever its token said.
  WorkerJoinCredential member = credential;
  member.member_key = member_key(fleet, credential.worker_join_id);
  save_worker_join_credential(layout, member);
  records = current_advertisements(layout, 7461, 7462);
  expect(records.size() == 2 && records[1].txt.at("join") == std::string(kJoinTxtMember),
         "a member advertises so");
}

void test_records_carry_no_key_material() {
  TemporaryDirectory scratch("svp-advertised-secrets");
  const WorkerLayout layout{.root = scratch.path / "Worker"};
  create_worker_layout(layout);
  const FleetSecret fleet = generate_fleet_secret();
  WorkerJoinCredential credential = make_credential(fleet);
  credential.member_key = member_key(fleet, credential.worker_join_id);
  save_worker_join_credential(layout, credential);
  (void)load_or_create_worker_id(layout);

  std::string output;
  for (const remote::ServiceAdvertisement& record : current_advertisements(layout, 7461, 7462)) {
    output += advertisement_line("192.0.2.7", record) + "\n";
  }
  const std::vector<std::pair<std::string, std::string>> secrets = {
      {"the member key", hex_of(*credential.member_key)},
      {"the worker key", hex_of(credential.worker_key)},
      {"the token's join key", hex_of(credential.token.join_key)},
      {"the worker token", encode_worker_token(credential.token)},
  };
  for (const auto& [what, text] : secrets) {
    expect(!text.empty() && output.find(text) == std::string::npos,
           what + " is not in the output");
  }
}

}  // namespace

int main() {
  return run_tests("svp-exec-worker-advertised-records-tests",
                   {
                       {"status records equal the advertisements",
                        test_records_equal_the_advertisements},
                       {"records carry no key material", test_records_carry_no_key_material},
                   });
}
