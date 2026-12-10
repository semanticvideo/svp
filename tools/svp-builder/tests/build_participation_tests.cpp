// The run report's `workers` record (build_participation.hpp) and which
// files count as its `outputs` (build_outputs.hpp).

#include "svp/builder/build_outputs.hpp"
#include "svp/builder/build_participation.hpp"
#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/video_build_parameters.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include <unistd.h>

namespace {

namespace fs = std::filesystem;
using svp::builder::BuildOutputRole;
using svp::builder::BuildParticipation;
using svp::builder::MacOutcome;
using svp::builder::MacParticipation;
using svp::exec::AttemptEvent;
using svp::exec::AttemptEventKind;

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << "\n";
    std::exit(1);
  }
}

// A clock the test moves by hand.
struct ManualClock {
  std::shared_ptr<std::int64_t> now = std::make_shared<std::int64_t>(0);
  BuildParticipation::NowMs reader() const {
    return [now = now] { return *now; };
  }
};

AttemptEvent attempt(AttemptEventKind kind, const std::string& executor, const std::string& lease) {
  return AttemptEvent{.kind = kind, .task_id = "task-" + lease, .attempt = 1,
                      .executor_id = executor, .lease_id = lease};
}

const MacParticipation& worker(const std::vector<MacParticipation>& macs,
                               const std::string& pairing_id) {
  for (const MacParticipation& mac : macs) {
    if (!mac.this_mac && mac.pairing_id == pairing_id) {
      return mac;
    }
  }
  require(false, "worker " + pairing_id + " is listed");
  return macs.front();
}

void test_attempts_count_for_the_mac_whose_executor_ran_them() {
  ManualClock clock;
  BuildParticipation participation(clock.reader());
  const auto scheduler = participation.new_scheduler();
  const std::string ocr_type = "type.a";
  const std::string window_type = "type.b";
  participation.consider_worker("w1");
  participation.worker_executor("remote-1", "w1");
  participation.worker_executor("remote-1-windows", "w1");
  participation.worker_outcome("w1", MacOutcome::used, {});

  const auto run = [&](const std::string& executor, const std::string& lease,
                       AttemptEventKind end, const std::string& type, std::int64_t lasts) {
    participation.observe(scheduler, attempt(AttemptEventKind::leased, executor, lease), type);
    *clock.now += lasts;
    participation.observe(scheduler, attempt(end, executor, lease), type);
  };
  run("remote-1", "l1", AttemptEventKind::committed, ocr_type, 20);
  run("remote-1", "l2", AttemptEventKind::committed, ocr_type, 30);
  run("remote-1-windows", "l3", AttemptEventKind::committed, window_type, 5);
  run("remote-1", "l4", AttemptEventKind::failed, ocr_type, 7);
  run("remote-1", "l5", AttemptEventKind::expired, ocr_type, 1);
  run("remote-1", "l6", AttemptEventKind::deadline_exceeded, ocr_type, 1);
  run("remote-1", "l7", AttemptEventKind::rejected, ocr_type, 0);
  // Any executor the fleet did not assign runs in this process.
  run("local-a", "l8", AttemptEventKind::committed, ocr_type, 11);
  run("local-b", "l9", AttemptEventKind::committed, "type.c", 4);

  const std::vector<MacParticipation> macs = participation.macs();
  require(macs.size() == 2, "this Mac and the one worker considered");
  const MacParticipation& here = macs.front();
  require(here.this_mac && here.pairing_id.empty() && here.address.empty(),
          "this Mac comes first, with no pairing id or address");
  require(here.outcome == MacOutcome::used, "this Mac is used");
  require(here.tasks_committed == 2, "this Mac's executors' commits count for it");
  require(here.tasks_by_type.at(ocr_type) == 1 && here.tasks_by_type.at("type.c") == 1,
          "this Mac's tasks by type");
  require(here.busy_ms == 15, "this Mac's leases, leased to end, summed");

  const MacParticipation& w1 = worker(macs, "w1");
  require(w1.tasks_committed == 3, "every executor assigned to a worker counts for it");
  require(w1.tasks_by_type.at(ocr_type) == 2 && w1.tasks_by_type.at(window_type) == 1,
          "the worker's tasks by type");
  require(w1.failed_attempts == 3, "failed, expired, and late attempts are failed attempts");
  require(w1.declined_leases == 1, "a rejected lease is declined");
  require(w1.busy_ms == 20 + 30 + 5 + 7 + 1 + 1, "the worker's leases, leased to end, summed");
}

void test_a_quarantined_worker_is_cut_off_and_its_open_leases_end() {
  ManualClock clock;
  BuildParticipation participation(clock.reader());
  const auto scheduler = participation.new_scheduler();
  participation.worker_executor("remote-1", "w1");
  participation.worker_executor("remote-1-windows", "w1");
  participation.scheduler_executor(scheduler, "remote-1");
  participation.scheduler_executor(scheduler, "remote-1-windows");
  participation.worker_outcome("w1", MacOutcome::used, "ready");
  participation.observe(scheduler, attempt(AttemptEventKind::leased, "remote-1", "l1"), "type.a");
  *clock.now += 40;
  participation.observe(
      scheduler,
      AttemptEvent{.kind = AttemptEventKind::executor_quarantined, .executor_id = "remote-1"},
      {});
  require(worker(participation.macs(), "w1").outcome == MacOutcome::used,
          "quarantining one executor leaves a worker's other executors usable");
  participation.observe(
      scheduler,
      AttemptEvent{.kind = AttemptEventKind::executor_quarantined,
                   .executor_id = "remote-1-windows"},
      {});
  // This process's own executor is never cut off.
  participation.observe(
      scheduler,
      AttemptEvent{.kind = AttemptEventKind::executor_quarantined, .executor_id = "local"}, {});
  const std::vector<MacParticipation> macs = participation.macs();
  const MacParticipation& w1 = worker(macs, "w1");
  require(w1.outcome == MacOutcome::cut_off, "a used worker the scheduler quarantined is cut off");
  require(w1.busy_ms == 40, "its abandoned lease ends when it is quarantined");
  require(macs.front().outcome == MacOutcome::used, "this Mac stays used");
}

void test_scheduler_leases_are_independent() {
  ManualClock clock;
  BuildParticipation participation(clock.reader());
  const auto outer = participation.new_scheduler();
  const auto nested = participation.new_scheduler();

  const auto leased = attempt(AttemptEventKind::leased, "local", "lease_1");
  participation.observe(outer, leased, "type.a");
  *clock.now = 10;
  participation.observe(nested, leased, "type.b");
  *clock.now = 30;
  participation.observe(nested, attempt(AttemptEventKind::committed, "local", "lease_1"),
                        "type.b");
  *clock.now = 40;
  require(participation.macs().front().busy_ms == 40 + 20,
          "nested and outer leases are timed separately, including the still-open outer lease");
  *clock.now = 50;
  participation.observe(outer, attempt(AttemptEventKind::committed, "local", "lease_1"),
                        "type.a");
  require(participation.macs().front().busy_ms == 50 + 20,
          "a snapshot does not end or double-count an open lease");
}

void test_outcomes_order_and_transfers() {
  BuildParticipation participation;
  for (const std::string id : {"w3", "w1", "w2", "w4"}) {
    participation.consider_worker(id);
  }
  participation.worker_outcome("w1", MacOutcome::used, "ready");
  participation.worker_outcome("w2", MacOutcome::cut_off, "stalled");
  participation.worker_outcome("w4", MacOutcome::over_cap, {});
  participation.worker_reached("w1", "host-a:1");
  participation.worker_supplied("w1", {.bytes_received = 100,
                                       .bytes_relayed = 50,
                                       .runtime_pushed = true,
                                       .model_bundles_pushed = {"m1", "m2"}});
  participation.worker_supplied("w1", {.bytes_received = 25,
                                       .bytes_relayed = 0,
                                       .runtime_pushed = false,
                                       .model_bundles_pushed = {"m2", "m3"}});
  // An executor's worker not considered before is considered then.
  participation.worker_executor("remote-5", "w5");

  const std::vector<MacParticipation> macs = participation.macs();
  require(macs.size() == 6, "this Mac and every worker considered");
  std::vector<std::string> order;
  for (std::size_t index = 1; index < macs.size(); ++index) {
    order.push_back(macs[index].pairing_id);
  }
  require((order == std::vector<std::string>{"w3", "w1", "w2", "w4", "w5"}),
          "workers in the order they were considered");
  require(worker(macs, "w3").outcome == MacOutcome::not_ready,
          "a worker considered and never given an outcome is not ready");
  require(worker(macs, "w2").outcome == MacOutcome::cut_off, "cut off");
  require(worker(macs, "w4").outcome == MacOutcome::over_cap, "over the cap");
  const MacParticipation& w1 = worker(macs, "w1");
  require(w1.outcome == MacOutcome::used && w1.address == "host-a:1", "used, at its address");
  require(w1.transfer.bytes_received == 125 && w1.transfer.bytes_relayed == 50,
          "each session's bytes add up");
  require(w1.transfer.runtime_pushed, "the runtime was pushed in one of its sessions");
  require((w1.transfer.model_bundles_pushed == std::vector<std::string>{"m1", "m2", "m3"}),
          "each bundle pushed is listed once");
  require(macs.front().transfer.bytes_received == 0, "this Mac receives nothing");
}

void write_bytes(const fs::path& path, std::size_t bytes) {
  std::ofstream(path, std::ios::binary) << std::string(bytes, 'x');
}

void test_outputs_are_the_candidates_written_and_still_there() {
  const fs::path dir = fs::temp_directory_path() /
                       ("svp-build-outputs-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  fs::create_directories(dir / "real" / "sub");
  fs::create_directory_symlink(dir / "real" / "sub", dir / "link");
  const fs::path written = dir / "real" / "out.svpi";
  const fs::path resized = dir / "out.resized.mov";
  const fs::path stale = dir / "stale.svp";
  const fs::path removed = dir / "gone.mp4";
  write_bytes(written, 7);
  write_bytes(resized, 3);
  write_bytes(stale, 5);

  const std::vector<svp::builder::BuildOutput> outputs = svp::builder::collect_build_outputs(
      {{.path = written, .role = BuildOutputRole::svpi},
       {.path = stale, .role = BuildOutputRole::package},
       {.path = removed, .role = BuildOutputRole::embedded},
       {.path = resized, .role = BuildOutputRole::resized_media},
       {.path = dir / "link" / ".." / "out.svpi", .role = BuildOutputRole::svpi}},
      // Named however the build named it: the same file through another path.
      {dir / "link" / ".." / "out.svpi", removed, resized});
  require(outputs.size() == 2, "a file the build did not write, or that is gone, is no output");
  require(outputs[0].path == fs::canonical(written) && outputs[0].bytes == 7 &&
              outputs[0].role == BuildOutputRole::svpi,
          "the written output, with its size and role, listed once");
  require(outputs[1].path == fs::canonical(resized) && outputs[1].bytes == 3 &&
              outputs[1].role == BuildOutputRole::resized_media,
          "the resized media left beside it");
  fs::remove_all(dir);
}

void test_the_primary_output_follows_the_output_format() {
  using svp::builder::batch::VideoOutputFormat;
  const fs::path out = "dir/name.svp";
  const auto svp = svp::builder::primary_build_output(VideoOutputFormat::svp, out);
  require(svp.role == BuildOutputRole::package &&
              svp.path == svp::builder::resolve_package_skeleton_output_paths(out).package_path,
          "an .svp build's output is its package");
  const fs::path other = "dir/name.json";
  require(svp::builder::primary_build_output(VideoOutputFormat::svp, other).path ==
              svp::builder::resolve_package_skeleton_output_paths(other).package_path,
          "wherever the build writes the package for --out");
  const auto svpi = svp::builder::primary_build_output(VideoOutputFormat::svpi, "a.svpi");
  require(svpi.role == BuildOutputRole::svpi && svpi.path == "a.svpi", "an SVPI build's sidecar");
  const auto embedded =
      svp::builder::primary_build_output(VideoOutputFormat::embedded_svpi, "a.mp4");
  require(embedded.role == BuildOutputRole::embedded && embedded.path == "a.mp4",
          "an embedded SVPI build's media");
}

}  // namespace

int main() {
  test_attempts_count_for_the_mac_whose_executor_ran_them();
  test_a_quarantined_worker_is_cut_off_and_its_open_leases_end();
  test_scheduler_leases_are_independent();
  test_outcomes_order_and_transfers();
  test_outputs_are_the_candidates_written_and_still_there();
  test_the_primary_output_follows_the_output_format();
  std::cout << "build participation tests passed\n";
  return 0;
}
