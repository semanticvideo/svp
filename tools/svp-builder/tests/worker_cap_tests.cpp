// --max-workers: fill_workers prepares candidates in order, all at once
// without a cap and otherwise at most N at a time, replacing each that is
// not ready until N are; prepare_paired_workers applies that to pairing
// records loaded from a pairing store and says how many it left out;
// SVP_MAX_WORKERS parses strictly; a --require-workers above the cap is
// refused.

#include "workers/worker_cap.hpp"

#include "svp/exec/blake3_digest.hpp"
#include "svp/exec/cancellation_token.hpp"
#include "svp/exec/worker/host_facts.hpp"
#include "svp/exec/worker/pairing_store.hpp"
#include "svp/exec/worker/worker_layout.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

namespace workers = svp::builder::workers;
namespace worker = svp::exec::worker;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

// Fake preparations: which candidates are ready, how many ran at once at
// most, and (optionally) a wait for `gather` candidates to be running
// together before any returns.
class FakeWorkers {
 public:
  explicit FakeWorkers(std::set<std::size_t> not_ready, std::size_t gather = 0)
      : not_ready_(std::move(not_ready)), gather_(gather) {}

  bool prepare(std::size_t candidate) {
    {
      std::unique_lock lock(mutex_);
      ++running_;
      most_at_once_ = std::max(most_at_once_, running_);
      changed_.notify_all();
      if (gather_ > 0) {
        changed_.wait_for(lock, std::chrono::seconds(5), [this] { return running_ >= gather_; });
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    const std::lock_guard lock(mutex_);
    --running_;
    if (candidate == throws_) {
      throw std::runtime_error("unreachable");
    }
    return !not_ready_.contains(candidate);
  }

  std::size_t most_at_once() {
    const std::lock_guard lock(mutex_);
    return most_at_once_;
  }
  void throw_for(std::size_t candidate) { throws_ = candidate; }

 private:
  std::set<std::size_t> not_ready_;
  std::size_t gather_;
  std::size_t throws_ = static_cast<std::size_t>(-1);
  std::mutex mutex_;
  std::condition_variable changed_;
  std::size_t running_ = 0;
  std::size_t most_at_once_ = 0;
};

std::vector<std::size_t> fill(std::size_t count, std::size_t max_workers, FakeWorkers& fake) {
  return workers::fill_workers(count, max_workers,
                               [&fake](std::size_t candidate) { return fake.prepare(candidate); });
}

void test_no_cap_prepares_every_candidate_at_once() {
  FakeWorkers fake({}, 3);
  require(fill(3, 0, fake) == std::vector<std::size_t>{0, 1, 2}, "no cap prepares every candidate");
  require(fake.most_at_once() == 3, "all at once");
  FakeWorkers above({}, 3);
  require(fill(3, 5, above) == std::vector<std::size_t>{0, 1, 2} && above.most_at_once() == 3,
          "a cap above the candidates is no cap");
}

void test_a_cap_prepares_the_first_candidates_only() {
  FakeWorkers fake({});
  require(fill(3, 2, fake) == std::vector<std::size_t>{0, 1},
          "--max-workers 2 with every candidate ready prepares the first two only");
  require(fake.most_at_once() <= 2, "never more than the cap at once");
}

void test_a_worker_that_is_not_ready_is_replaced() {
  FakeWorkers fake({0});
  require(fill(3, 2, fake) == std::vector<std::size_t>{0, 1, 2},
          "candidate 0 is not ready, so candidate 2 takes its place");
  FakeWorkers thrower({});
  thrower.throw_for(1);
  require(fill(3, 2, thrower) == std::vector<std::size_t>{0, 1, 2},
          "a preparation that throws counts as not ready and is replaced");
  FakeWorkers none({0, 1, 2});
  require(fill(3, 2, none) == std::vector<std::size_t>{0, 1, 2},
          "filling stops when the candidates run out");
}

void test_replacements_keep_to_the_cap() {
  FakeWorkers fake({0, 1, 2, 3, 4});
  require(fill(6, 2, fake) == std::vector<std::size_t>{0, 1, 2, 3, 4, 5},
          "every candidate is tried when none but the last is ready");
  require(fake.most_at_once() <= 2, "replacements never run more than the cap at once");
}

worker::CoordinatorPairingRecord pairing_record() {
  worker::CoordinatorPairingRecord record;
  record.key = worker::generate_pairing_key();
  record.created_at = "2026-11-19T12:00:00Z";
  record.worker =
      worker::WorkerEndpoint{.ssh_target = "worker@example.invalid",
                             .user = "worker",
                             .uid = 501,
                             .home = "/Users/worker",
                             .root = "/Users/worker/Library/Application Support/SVP/Worker",
                             .service_mode = worker::WorkerServiceMode::user_agent,
                             .label = std::string(worker::kWorkerJobLabel),
                             .plist = "/Users/worker/Library/LaunchAgents/org.svp.worker.plist",
                             .arch = "arm64",
                             .os = worker::OsIdentity{.product_version = "27.0.1",
                                                      .build = "26A434"}};
  record.runtime_id = svp::exec::blake3_digest(std::string_view("runtime"));
  record.runtime_kind = worker::RuntimeKind::builder_only;
  return record;
}

void test_paired_workers_from_a_pairing_store() {
  std::string pattern =
      (std::filesystem::temp_directory_path() / "svp-worker-cap-XXXXXX").string();
  require(::mkdtemp(pattern.data()) != nullptr, "mkdtemp");
  const std::filesystem::path scratch = pattern;
  require(::setenv("SVP_PAIRINGS_DIR", (scratch / "Pairings").c_str(), 1) == 0, "setenv");
  const worker::PairingDirectory store(worker::default_coordinator_pairings_dir());
  std::vector<std::string> ids;
  for (int index = 0; index < 3; ++index) {
    const worker::CoordinatorPairingRecord record = pairing_record();
    store.write(record.key.pairing_id, worker::encode_coordinator_pairing(record));
    ids.push_back(record.key.pairing_id);
  }
  std::sort(ids.begin(), ids.end());
  // As PairedWorkerFleet::prepare loads them.
  const std::vector<worker::CoordinatorPairingRecord> records = worker::load_coordinator_pairings(
      worker::PairingDirectory(worker::default_coordinator_pairings_dir()));
  ::unsetenv("SVP_PAIRINGS_DIR");
  std::error_code ignored;
  std::filesystem::remove_all(scratch, ignored);
  require(records.size() == 3, "three pairings load");

  std::vector<std::string> prepared_ids;
  std::mutex mutex;
  const workers::PreparedWorkers capped =
      workers::prepare_paired_workers(records, 1, [&](std::size_t index) {
        const std::lock_guard lock(mutex);
        prepared_ids.push_back(records[index].key.pairing_id);
        return true;
      });
  require(capped.prepared == std::vector<std::size_t>{0} &&
              prepared_ids == std::vector<std::string>{ids[0]},
          "--max-workers 1 prepares the first pairing in pairing id order");
  require(capped.left_out == "--max-workers 1: 2 of 3 paired worker(s) left out",
          "and gives the line saying how many it left out");

  const workers::PreparedWorkers all =
      workers::prepare_paired_workers(records, 0, [](std::size_t) { return true; });
  require(all.prepared == std::vector<std::size_t>{0, 1, 2} && !all.left_out,
          "without a cap every pairing is prepared and nothing is said");
}

void test_cancelled_fill_does_not_report_a_filled_cap() {
  const std::vector<worker::CoordinatorPairingRecord> records(3);
  constexpr std::size_t max_workers = 1;
  svp::exec::CancellationToken cancellation;
  const auto capped = workers::prepare_paired_workers(
      records, max_workers, [](std::size_t) { return true; }, {}, &cancellation);
  const auto cancelled = workers::prepare_paired_workers(
      records, max_workers, [&](std::size_t) {
        cancellation.request();
        return true;  // Stop the fill, just as the fleet does on cancellation.
      }, {}, &cancellation);
  require(capped.prepared == cancelled.prepared && capped.prepared.size() == max_workers,
          "the same number of candidates ran in both fills");
  require(capped.left_out && !capped.cancelled && !cancelled.left_out && cancelled.cancelled,
          "only the fill that reached the ready cap reports workers left out by the cap");
}

// As PairedWorkerFleet::prepare stores them: an outcome per prepared worker,
// one that throws reported as not ready with why.
struct Outcome {
  bool ready = false;
  std::string problem;
};

void test_a_preparation_that_throws_leaves_a_worker_not_used() {
  std::vector<std::optional<Outcome>> outcomes(3);
  const std::vector<std::size_t> prepared =
      workers::fill_workers(3, 0, [&outcomes](std::size_t index) {
        outcomes[index] = workers::outcome_or_problem<Outcome>(
            [index]() -> Outcome {
              if (index == 1) {
                throw std::runtime_error("the worker went away");
              }
              if (index == 2) {
                throw 42;  // not a std::exception
              }
              return Outcome{.ready = true, .problem = {}};
            },
            [](const std::string& why) { return Outcome{.ready = false, .problem = why}; });
        return outcomes[index]->ready;
      });
  require(prepared == std::vector<std::size_t>{0, 1, 2}, "every worker was prepared");
  // Guards both catch clauses in outcome_or_problem: without them the
  // entries stay empty.
  require(outcomes[0] && outcomes[0]->ready, "a worker that prepared is ready");
  require(outcomes[1] && !outcomes[1]->ready && outcomes[1]->problem == "the worker went away",
          "a std::exception leaves the worker not used, with its message");
  require(outcomes[2] && !outcomes[2]->ready && outcomes[2]->problem == "unknown error",
          "any other throw leaves the worker not used too");
}

void test_max_workers_from_the_environment_parses_strictly() {
  require(workers::parse_max_workers("0") == 0 && workers::parse_max_workers("12") == 12,
          "whole numbers parse");
  for (const char* bad : {"", "abc", "-1", "2.5", " 2", "2 ", "+2", "99999999999999999999999"}) {
    require(!workers::parse_max_workers(bad), std::string("`") + bad + "` is refused");
  }
}

void test_require_workers_above_the_cap_is_refused() {
  const std::optional<std::string> problem = workers::worker_cap_problem(3, 2);
  require(problem && problem->find("--require-workers 3") != std::string::npos &&
              problem->find("--max-workers 2") != std::string::npos,
          "--require-workers 3 with --max-workers 2 is refused, naming both");
  require(!workers::worker_cap_problem(2, 2) && !workers::worker_cap_problem(3, 0),
          "equal to the cap, or no cap, is accepted");
}

void test_workers_started_first_follows_the_cap() {
  // fill_workers starts these first and fills to as many ready (the tests
  // above); the worker_supply stage counts them from the start.
  require(workers::workers_started_first(5, 0) == 5, "no cap starts every candidate");
  require(workers::workers_started_first(5, 2) == 2, "a cap starts that many first");
  require(workers::workers_started_first(2, 5) == 2, "a cap above the count starts every one");
}

}  // namespace

int main() {
  test_no_cap_prepares_every_candidate_at_once();
  test_a_cap_prepares_the_first_candidates_only();
  test_a_worker_that_is_not_ready_is_replaced();
  test_replacements_keep_to_the_cap();
  test_paired_workers_from_a_pairing_store();
  test_cancelled_fill_does_not_report_a_filled_cap();
  test_a_preparation_that_throws_leaves_a_worker_not_used();
  test_max_workers_from_the_environment_parses_strictly();
  test_require_workers_above_the_cap_is_refused();
  test_workers_started_first_follows_the_cap();
  std::cout << "worker cap tests passed\n";
  return 0;
}
