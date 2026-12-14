#include "workers/joining_executor.hpp"
#include "workers/silence_watch.hpp"

#include "exec_test_support.hpp"
#include "svp/exec/scheduler.hpp"
#include "svp/vision/tasks/ocr_frame_batch_parameters.hpp"

namespace {

using namespace svp::exec;
using namespace svp::exec::test;
using namespace svp::builder::workers;

const std::string audio(svp::audio::tasks::kAsrChunkBatchTaskType);
const std::string video(svp::vision::tasks::kOcrFrameBatchTaskType);

class CancelledStream final : public remote::RemoteStream {
 public:
  std::size_t read_some(std::span<std::byte>) override { return 0; }
  void write_all(std::span<const std::byte>) override {}
  remote::TlsSession tls_session() const override { return {}; }
  std::string peer_description() const override { return {}; }

  void cancel() override {
    const std::lock_guard lock(mutex_);
    cancelled_ = true;
    changed_.notify_one();
  }

  bool wait_for_cancellation() {
    std::unique_lock lock(mutex_);
    return changed_.wait_for(lock, std::chrono::seconds(3), [&] { return cancelled_; });
  }

 private:
  std::mutex mutex_;
  std::condition_variable changed_;
  bool cancelled_ = false;
};

// Immediate replies keep the test driven by graph events, without sleeps,
// deadlines or assumptions about the speed of a real transfer.
class Immediate final : public Executor {
 public:
  explicit Immediate(std::string name) : name_(std::move(name)) {}
  std::string_view id() const override { return name_; }
  std::size_t slots() const override { return 1; }
  void start(ExecutorEvents& events) override { events_ = &events; }
  void assign(const TaskSpec& spec, const Lease& lease) override {
    const auto payload = to_bytes(spec.task_id);
    TaskResult result;
    result.task_id = spec.task_id;
    result.attempt = lease.attempt;
    result.execution = sample_execution();
    result.outputs = {{.blake3 = blake3_digest(payload), .bytes = payload.size(),
                       .media_type = "text/plain", .role = "observation"}};
    result.output_digest = compute_output_digest(result.outputs);
    events_->attempt_finished(lease.lease_id, {.result = result, .payloads = {payload}});
  }
  void cancel(std::string_view) override {}
  void lease_expired(std::string_view) override {}
  void stop() override {}

 private:
  std::string name_;
  ExecutorEvents* events_ = nullptr;
};

TaskGraph sequence() {
  std::vector<TaskNode> nodes;
  for (const auto& type : {video, audio, video}) {
    auto spec = sample_task_spec();
    spec.task_type = type;
    spec.task_id = "task.step_" + std::to_string(nodes.size());
    spec.depends_on.clear();
    if (!nodes.empty()) spec.depends_on.push_back(nodes.back().spec.task_id);
    nodes.push_back({.spec = spec, .order_key = {.lane = "steps", .ordinals = {nodes.size()}}});
  }
  return TaskGraph(std::move(nodes));
}

void overlap() {
  const auto graph = sequence();
  auto live = std::make_shared<LiveWorkers>(2);
  const Capacities capacities{{audio, {.slots = 1}}, {video, {.slots = 1}}};
  live->calibrated(0, capacities);
  live->calibrated(1, capacities);
  expect(live->wait_for_minimum(2), "audio-ready participants qualify before transfer");
  auto make = [](std::size_t slots) {
    expect(slots == 1, "factory gets measured capacity");
    return std::make_unique<Immediate>("remote");
  };
  JoiningExecutor first(live, 0, "first", video, make);
  JoiningExecutor second(live, 1, "second", video, make);
  JoiningExecutor speech(live, 0, "speech", audio, make);
  Immediate local("local");
  std::vector<Executor*> cluster{&first, &second, &speech, &local};
  std::vector<Executor*> alone{&local};
  const SteadyClock clock;
  const Scheduler scheduler({}, clock);
  InMemoryResultCommitSink remote_sink;
  InMemoryResultCommitSink local_sink;
  std::vector<std::string> leases;
  const auto observer = [&](const AttemptEvent& event) {
    if (event.kind != AttemptEventKind::leased) return;
    leases.push_back(event.executor_id);
    if (event.executor_id == "speech") {
      expect(!first.slots() && !second.slots(), "neither copy is ready at speech start");
      live->verified(1);
    }
  };
  expect(scheduler.run(graph, cluster, remote_sink, kNotCancelled, observer).status ==
             BuildStatus::succeeded, "distributed build");
  expect(leases == std::vector<std::string>{"local", "speech", "second"},
         "local video starts first, audio starts during transfer, second joins before first");
  expect(scheduler.run(graph, alone, local_sink, kNotCancelled).status == BuildStatus::succeeded,
         "a local executor alone needs no readiness state");
  for (const auto& result : local_sink.results()) {
    expect(result.executor_id == "local", "local placement unchanged");
    expect(result.payloads == remote_sink.find(result.result.task_id)->payloads,
           "same bytes across placements");
  }
}

void readiness() {
  LiveWorkers live(2);
  live.verified(0);
  expect(!live.capacity(0, video), "a copy alone cannot invent capacity");
  live.calibrated(0, {{video, {.slots = 3}}});
  expect(live.capacity(0, video)->slots == 3, "late calibration supplies the measured size");
  live.calibrated(1, {{audio, {.slots = 2}}, {video, {.slots = 4}}});
  expect(live.capacity(1, audio)->slots == 2 && !live.capacity(1, video),
         "the other worker's verified copy grants no video slots here");
  live.failed(1);
  live.finish();
  expect(!live.wait_for_minimum(2) && !live.capacity(1, audio), "failed worker withdrawn");
  expect(!needs_video(svp::audio::tasks::kDiarizeWindowTaskType) &&
         !needs_video(svp::vision::tasks::kEmbedTextBatchTaskType) && needs_video("future.type"),
         "only explicitly independent tasks bypass the source");
}

void capped_replacements_cannot_overlap() {
  LiveWorkers live(2, true);
  expect(live.may_offer(audio), "preparing workers can join an already running stage");
  live.calibrated(0, {{audio, {.slots = 1}}});
  expect(!live.capacity(0, audio), "a capped worker with an unverified copy cannot take a lease");
  live.failed(0);
  live.calibrated(1, {{audio, {.slots = 2}}});
  live.verified(1);
  expect(!live.capacity(0, audio) && live.capacity(1, audio)->slots == 2,
         "only the verified replacement advertises slots");
  live.finish();
  expect(live.may_offer(audio) && !live.may_offer(video),
         "after preparation only verified calibrated task types are offered");
}

void transfer_watch_cancels_without_stall() {
  CancelledStream stream;
  CancellationToken cancellation;
  SilenceWatch watch(stream, std::nullopt, [&] { return cancellation.requested(); });
  cancellation.request();
  expect(stream.wait_for_cancellation(), "the build token closes an active supply stream");
  expect(watch.stopped_by_request() && !watch.expired(), "cancellation is independent of stalls");
}

}  // namespace

int main() {
  return run_tests("supply overlap", {{"scheduler overlap and local parity", overlap},
                                       {"independent readiness and failure", readiness},
                                       {"capped worker replacement", capped_replacements_cannot_overlap},
                                       {"transfer cancellation without a stall", transfer_watch_cancels_without_stall}});
}
