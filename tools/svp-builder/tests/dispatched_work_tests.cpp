// The --distributed build's dispatched vision work (M4): running one stage's
// tasks across this Mac and the workers (run_subtasks), the dispatchers'
// hand-back rules, the leases workers declined, the capacity calibration
// graph of a dispatched type, which measurements `workers sync` takes ahead
// of builds, and which vision and audio work a build dispatches.

#include "calibration/audio_capacity_workloads.hpp"
#include "calibration/calibration_plan.hpp"
#include "calibration/capacity_sweep.hpp"
#include "calibration/dispatched_capacity_workloads.hpp"
#include "calibration/sherpa_library_naming.hpp"
#include "engine/declined_lease_tally.hpp"
#include "engine/distributed_audio_work.hpp"
#include "engine/distributed_vision_work.hpp"
#include "engine/local_slot_memory.hpp"
#include "engine/memory_admitting_executor.hpp"
#include "engine/stage_output_access.hpp"
#include "engine/subtask_run.hpp"
#include "engine/vision_work_dispatch.hpp"

#include "svp/builder/build_participation.hpp"
#include "svp/exec/exec_error.hpp"
#include "svp/exec/in_process_executor.hpp"
#include "svp/exec/output_digest.hpp"
#include "svp/exec/parameters_digest.hpp"
#include "svp/exec/retry_policy.hpp"
#include "svp/exec/task_registry.hpp"
#include "svp/audio/sherpa_diarization.hpp"
#include "svp/exec/blake3_digest.hpp"
#include "svp/audio/tasks/asr_chunk_batch.hpp"
#include "svp/audio/tasks/diarize_window.hpp"
#include "svp/vision/dispatched_work.hpp"
#include "svp/vision/tasks/embed_text_batch_parameters.hpp"
#include "svp/vision/tasks/embed_text_batch_spec.hpp"
#include "svp/vision/tasks/ocr_crop_batch_parameters.hpp"
#include "svp/vision/tasks/ocr_frame_batch_parameters.hpp"
#include "svp/vision/tasks/track_window_parameters.hpp"

#include <algorithm>
#include <atomic>
#include <functional>
#include <new>
#include <system_error>
#include <cstdlib>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <filesystem>
#include <fstream>
#include <optional>
#include <unistd.h>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace engine = svp::builder::engine;
namespace exec = svp::exec;
namespace vision = svp::vision;
namespace tasks = svp::vision::tasks;

constexpr const char* kEchoType = "test.echo";

void require(bool condition, const std::string& message) {
  if (!condition) {
    std::cerr << "Test failed: " << message << "\n";
    std::exit(1);
  }
}

std::vector<std::byte> bytes_of(const std::string& text) {
  std::vector<std::byte> bytes(text.size());
  for (std::size_t index = 0; index < text.size(); ++index) {
    bytes[index] = static_cast<std::byte>(text[index]);
  }
  return bytes;
}

// A task type whose one output is its own task ID: results are easy to
// match to the tasks they came from.
void register_echo(exec::TaskTypeRegistry& registry, engine::StageOutputAccess& outputs) {
  registry.register_type(exec::TaskTypeDefinition{
      .name = kEchoType,
      .version = 1,
      .validate_parameters = [](const nlohmann::json&) { return std::nullopt; },
      .execute = [&outputs](const exec::TaskSpec& spec, const exec::ResolvedInputs&,
                            const exec::CancellationToken&) {
        exec::TaskResult result;
        result.task_id = spec.task_id;
        result.attempt = 1;
        result.status = exec::TaskStatus::succeeded;
        result.execution.worker_session_id = "ws_unstamped";
        result.outputs = {outputs.put(bytes_of(spec.task_id), "text/plain", "echo")};
        result.output_digest = exec::compute_output_digest(result.outputs);
        return result;
      }});
}

std::vector<exec::TaskNode> echo_nodes(std::size_t count) {
  std::vector<exec::TaskNode> nodes;
  for (std::size_t index = 0; index < count; ++index) {
    exec::TaskSpec spec;
    spec.build_session_id = "bs_test";
    spec.task_id = "task.test.echo.items_" + std::to_string(1000 + index);
    spec.task_type = kEchoType;
    spec.task_type_version = 1;
    spec.parameters = {{"index", index}};
    spec.parameters_blake3 = exec::compute_parameters_blake3(spec.parameters);
    spec.cache_key = spec.parameters_blake3;
    spec.resources = {.est_peak_rss_mb = 0, .est_cpu_threads = 1, .est_seconds = 1};
    nodes.push_back({.spec = std::move(spec),
                     .order_key = {.lane = "test.echo", .ordinals = {index}}});
  }
  return nodes;
}

// A worker that is lost on every attempt it takes (its process killed or its
// network gone mid-task).
class LostWorker final : public exec::Executor {
 public:
  explicit LostWorker(std::string id) : id_(std::move(id)) {}
  std::string_view id() const override { return id_; }
  std::size_t slots() const override { return 2; }
  void start(exec::ExecutorEvents& events) override { events_ = &events; }
  void assign(const exec::TaskSpec&, const exec::Lease& lease) override {
    ++assigned;
    events_->attempt_failed(lease.lease_id, exec::AttemptFailureKind::executor_lost,
                            "worker process killed");
  }
  void cancel(std::string_view) override {}
  void lease_expired(std::string_view) override {}
  void stop() override {}

  std::atomic<std::size_t> assigned{0};

 private:
  std::string id_;
  exec::ExecutorEvents* events_ = nullptr;
};

class LostWorkers final : public svp::builder::DispatchedWorkerExecutors {
 public:
  std::vector<std::unique_ptr<exec::Executor>> make(std::string_view task_type) override {
    requested.insert(std::string(task_type));
    std::vector<std::unique_ptr<exec::Executor>> executors;
    executors.push_back(std::make_unique<LostWorker>("worker.lost"));
    return executors;
  }
  std::set<std::string> requested;
};

engine::VisionDispatchSetup echo_setup(std::size_t coordinator_slots) {
  engine::VisionDispatchSetup setup;
  setup.build_session_id = "bs_test";
  setup.capacity[kEchoType] = {.coordinator_slots = coordinator_slots, .seconds_per_item = 1.0};
  return setup;
}

// Every task commits exactly once and comes back in node order, even when a
// worker loses every attempt it takes: the attempts are retried on this
// Mac's slots.
void test_lost_worker_tasks_run_here() {
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs;
  register_echo(registry, outputs);
  engine::VisionDispatchSetup setup = echo_setup(2);
  auto workers = std::make_shared<LostWorkers>();
  setup.workers = workers;
  std::vector<std::string> committed;
  const engine::SubtaskRunRequest request{
      .task_type = kEchoType,
      .nodes = echo_nodes(9),
      .on_committed = [&](const exec::TaskNode& node) { committed.push_back(node.spec.task_id); }};
  const std::vector<exec::CommittedResult> results =
      engine::run_subtasks(request, setup, registry, outputs);
  require(results.size() == 9 && committed.size() == 9, "every task commits once");
  for (std::size_t index = 0; index < results.size(); ++index) {
    require(results[index].result.task_id == request.nodes[index].spec.task_id &&
                results[index].payloads.size() == 1 &&
                results[index].payloads.front() == bytes_of(request.nodes[index].spec.task_id),
            "results come back in node order with their own outputs");
  }
  require(workers->requested == std::set<std::string>{kEchoType},
          "fresh worker executors are made for the stage's type");
}

// No executor for the type, or a task that fails everywhere: the stage gets
// DispatchedWorkError (the build fails), never partial outcomes.
void test_undeliverable_runs_fail() {
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs;
  register_echo(registry, outputs);
  bool threw = false;
  try {
    (void)engine::run_subtasks({.task_type = "test.unknown", .nodes = echo_nodes(1), .on_committed = {}},
                               echo_setup(1), registry, outputs);
  } catch (const vision::DispatchedWorkError&) {
    threw = true;
  }
  require(threw, "a type this build does not dispatch is an error");

  engine::VisionDispatchSetup only_lost = echo_setup(0);
  only_lost.workers = std::make_shared<LostWorkers>();
  threw = false;
  try {
    (void)engine::run_subtasks({.task_type = kEchoType, .nodes = echo_nodes(2), .on_committed = {}},
                               only_lost, registry, outputs);
  } catch (const vision::DispatchedWorkError& error) {
    threw = std::string(error.what()).find("failed") != std::string::npos;
  }
  require(threw, "tasks that no executor completes fail the stage");
  require(engine::run_subtasks({.task_type = kEchoType, .nodes = {}, .on_committed = {}},
                               echo_setup(1), registry, outputs)
              .empty(),
          "no tasks is no run");
}

// A dispatcher hands the work back (nullopt) when its type is not dispatched
// in this build or the stage's model is not one the workers were given.
void test_dispatchers_hand_back_unplanned_work() {
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs;
  auto setup = std::make_shared<engine::VisionDispatchSetup>();
  setup->build_session_id = "bs_test";
  setup->capacity[std::string(tasks::kEmbedTextBatchTaskType)] = {.coordinator_slots = 1,
                                                                   .seconds_per_item = 0.01};
  const svp::package::VisionWorkDispatch dispatch =
      engine::make_vision_work_dispatch(setup, registry, outputs);
  const vision::DispatchedModel model{.model_id = "model_nomic_embed_text_v1_5",
                                      .execution_provider = "cpu",
                                      .threads = {.intra_op = 2, .inter_op = 1}};
  const std::vector<vision::TextEmbeddingItem> text_items{{.id = "a", .text = "alpha"}};
  const std::vector<std::size_t> text_tokens{8};
  require(!dispatch
               .text_embeddings({.producer = vision::kTextObservationInputKind,
                                 .items = text_items,
                                 .longest_input_tokens = text_tokens},
                                model, 768, {})
               .has_value(),
          "a model the workers were not given is embedded by the stage");
  require(!dispatch.evidence_crops({{.ordinal = 0, .seek_us = 0, .left = 0, .top = 0, .width = 8,
                                     .height = 8, .image_format = "jpeg", .jpeg_quality = 95}},
                                   vision::PpOcrOptions{}, {})
               .has_value(),
          "a type this build does not dispatch is done by the stage");
  require(!dispatch.depth_frames({}, model, {}).has_value() &&
              !dispatch.keyframe_embeddings({}, model, 768, {}).has_value(),
          "undispatched types hand their work back");
}

// A worker fleet whose executors cannot be made (the network or the system
// failed under it).
class FailingWorkers final : public svp::builder::DispatchedWorkerExecutors {
 public:
  explicit FailingWorkers(std::function<void()> fail) : fail_(std::move(fail)) {}
  std::vector<std::unique_ptr<exec::Executor>> make(std::string_view) override {
    fail_();
    return {};
  }

 private:
  std::function<void()> fail_;
};

// Whatever goes wrong while a dispatcher delivers (scheduler, executors,
// transport, memory), it leaves as DispatchedWorkError, the one exception
// the stages rethrow instead of recording as a blocker; its message is kept.
void test_dispatcher_failures_fail_the_build() {
  const std::vector<std::pair<std::string, std::function<void()>>> failures = {
      {"socket refused", [] {
         throw std::system_error(std::make_error_code(std::errc::connection_refused),
                                 "socket refused");
       }},
      {"graph broke", [] { throw exec::ExecError(exec::ExecErrorCode::invalid_value, "graph broke"); }},
      {"bad_alloc", [] { throw std::bad_alloc(); }},
  };
  for (const auto& [what, fail] : failures) {
    exec::TaskTypeRegistry registry;
    engine::StageOutputAccess outputs(engine::StageOutputRetention::release_after_read);
    auto setup = std::make_shared<engine::VisionDispatchSetup>();
    setup->build_session_id = "bs_test";
    setup->capacity[std::string(tasks::kEmbedTextBatchTaskType)] = {.coordinator_slots = 1,
                                                                     .seconds_per_item = 0.01};
    exec::Blake3Digest digest{};
    digest.fill(0x44);
    setup->model_refs = {{.model_id = "model_nomic_embed_text_v1_5",
                          .model_bundle_id = "model_nomic_embed_text_v1_5@test+blake3_" +
                                             exec::blake3_hex(digest).substr(0, 12),
                          .bundle_blake3 = digest}};
    setup->workers = std::make_shared<FailingWorkers>(fail);
    const svp::package::VisionWorkDispatch dispatch =
        engine::make_vision_work_dispatch(setup, registry, outputs);
    const vision::DispatchedModel model{.model_id = "model_nomic_embed_text_v1_5",
                                        .execution_provider = "cpu",
                                        .threads = {.intra_op = 2, .inter_op = 1}};
    bool converted = false;
    try {
      const std::vector<vision::TextEmbeddingItem> text_items{{.id = "a", .text = "alpha"}};
      const std::vector<std::size_t> text_tokens{8};
      (void)dispatch.text_embeddings({.producer = vision::kTextObservationInputKind,
                                      .items = text_items,
                                      .longest_input_tokens = text_tokens},
                                     model, 768, {});
    } catch (const vision::DispatchedWorkError& error) {
      converted = std::string(error.what()).find(what) != std::string::npos;
    } catch (...) {
    }
    require(converted, what + " leaves the dispatcher as DispatchedWorkError, message kept");
  }
}

// The coordinator's dispatched outputs are released once read back, so its
// memory does not grow with a stage's item count; the default store keeps
// them (whole-stage and OCR frame-batch tasks are unchanged).
void test_dispatched_outputs_are_released() {
  const std::vector<std::byte> bytes = bytes_of("vector");
  engine::StageOutputAccess releasing(engine::StageOutputRetention::release_after_read);
  const exec::ArtifactRef ref = releasing.put(bytes, "text/plain", "echo");
  (void)releasing.put(bytes, "text/plain", "echo");  // the same bytes from a second task
  exec::TaskResult result;
  result.task_id = "task.test.echo.items_1000";
  result.outputs = {ref};
  require(releasing.read_outputs(result).front() == bytes && releasing.stored_outputs() == 1,
          "bytes another task put stay until that task's read");
  require(releasing.read_outputs(result).front() == bytes && releasing.stored_outputs() == 0,
          "bytes go once every put was read");
  bool missing = false;
  try {
    (void)releasing.read_outputs(result);
  } catch (const std::runtime_error&) {
    missing = true;
  }
  require(missing, "released bytes are gone");

  engine::StageOutputAccess keeping;
  (void)keeping.put(bytes, "text/plain", "echo");
  (void)keeping.read_outputs(result);
  (void)keeping.read_outputs(result);
  require(keeping.stored_outputs() == 1, "the default store keeps outputs");

  // A whole dispatched run leaves nothing behind.
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs(engine::StageOutputRetention::release_after_read);
  register_echo(registry, outputs);
  const auto results = engine::run_subtasks(
      {.task_type = kEchoType, .nodes = echo_nodes(12), .on_committed = {}}, echo_setup(3),
      registry, outputs);
  require(results.size() == 12 && outputs.stored_outputs() == 0,
          "a stage's dispatched outputs are released as they are committed");
}

// The sweep graph of a dispatched type: step k runs k warm-ups, then k timed
// copies of the batch after all of them, after the previous step.
void test_dispatched_calibration_graph() {
  exec::TaskSpec batch = echo_nodes(1).front().spec;
  exec::TaskSpec warm_up = echo_nodes(2).back().spec;
  const svp::builder::calibration::CapacityWorkload workload{
      .name = "ocr.crop_batch", .batch = batch, .warm_up = warm_up, .items_per_batch = 48};
  const auto graph = svp::builder::calibration::capacity_calibration_graph(workload, 3);
  require(graph.nodes.size() == 2 * (1 + 2 + 3), "k warm-ups and k timed tasks per step");
  require(graph.timed_step.size() == 6 && graph.timed_step.at(
              "task.calibration.ocr.crop_batch.slots_3.chain_2.batch_0") == 3,
          "timed tasks are named and stepped");
  const exec::TaskGraph built(graph.nodes);  // valid DAG, unique IDs and order keys
  require(built.size() == graph.nodes.size(), "the sweep is a valid graph");
  require(svp::builder::calibration::capacity_max_slots(8ULL << 30, 2ULL << 30, 10, 384) == 10 &&
              svp::builder::calibration::capacity_max_slots(8ULL << 30, 2ULL << 30, 10, 1024) == 6 &&
              svp::builder::calibration::capacity_max_slots(1ULL << 30, 2ULL << 30, 10, 384) == 1,
          "slots are bounded by memory per type and by CPUs, at least one");
}

// The vision work a build dispatches follows the model cache and the thread
// plan: no bundle or a thread count left to each Mac, no dispatch.
void test_planned_vision_work() {
  const std::filesystem::path empty =
      std::filesystem::temp_directory_path() / "svp-dispatch-empty-model-cache";
  std::filesystem::create_directories(empty);
  svp::models::ThreadPlan plan;
  plan.text_embedding = {.intra_op = 2, .inter_op = 1};
  plan.visual_entity_embedding = {.intra_op = 2, .inter_op = 1};
  plan.depth = {.intra_op = 2, .inter_op = 1};
  const svp::builder::DistributedVisionWork none = engine::plan_distributed_vision_work(empty, plan);
  require(none.evidence_crops && !none.text_embeddings && !none.keyframe_embeddings && !none.depth,
          "models missing from the cache are not dispatched");
  std::filesystem::remove_all(empty);

  // Needs a real model cache; CI points SVP_MODEL_CACHE_ROOT at a directory
  // with no model assets.
  const char* cache = std::getenv("SVP_MODEL_CACHE_ROOT");
  std::error_code error;
  if (cache == nullptr || *cache == '\0' || !std::filesystem::is_directory(cache, error) ||
      std::filesystem::is_empty(cache, error)) {
    return;
  }
  const svp::builder::DistributedVisionWork all = engine::plan_distributed_vision_work(cache, plan);
  require(all.text_embeddings && all.keyframe_embeddings && all.depth && all.embedding_dim > 0,
          "every cached model is dispatched");
  require(all.text_embeddings->model.threads == plan.text_embedding &&
              all.depth->model.threads == plan.depth,
          "dispatched models carry the thread plan's counts");
  plan.depth = {};  // left to each Mac
  require(!engine::plan_distributed_vision_work(cache, plan).depth,
          "host-chosen thread counts are not dispatched");
}


// A worker whose admission declines every lease it is offered (its memory
// is spoken for).
class DecliningWorker final : public exec::Executor {
 public:
  explicit DecliningWorker(std::string id) : id_(std::move(id)) {}
  std::string_view id() const override { return id_; }
  std::size_t slots() const override { return 2; }
  void start(exec::ExecutorEvents& events) override { events_ = &events; }
  void assign(const exec::TaskSpec&, const exec::Lease& lease) override {
    events_->attempt_rejected(lease.lease_id, "insufficient_memory",
                              "task needs 2304 MiB but the worker has 4000 MiB available");
  }
  void cancel(std::string_view) override {}
  void lease_expired(std::string_view) override {}
  void stop() override {}

 private:
  std::string id_;
  exec::ExecutorEvents* events_ = nullptr;
};

class DecliningWorkers final : public svp::builder::DispatchedWorkerExecutors {
 public:
  std::vector<std::unique_ptr<exec::Executor>> make(std::string_view) override {
    std::vector<std::unique_ptr<exec::Executor>> executors;
    executors.push_back(std::make_unique<DecliningWorker>("worker.declining"));
    return executors;
  }
};

// Collects what a block writes to stderr.
class CapturedStderr {
 public:
  CapturedStderr() : previous_(std::cerr.rdbuf(captured_.rdbuf())) {}
  ~CapturedStderr() { std::cerr.rdbuf(previous_); }
  std::string text() const { return captured_.str(); }

 private:
  std::ostringstream captured_;
  std::streambuf* previous_;
};

// Leases a worker declined are counted per executor and code and reported
// with the last reason; other attempt events are not declines.
void test_declined_lease_tally() {
  engine::DeclinedLeaseTally tally;
  require(tally.summary("asr.chunk_batch").empty(), "nothing declined, nothing reported");
  const auto event = [](exec::AttemptEventKind kind, std::string executor, std::string detail) {
    return exec::AttemptEvent{.kind = kind,
                              .task_id = "task.test",
                              .attempt = 1,
                              .executor_id = std::move(executor),
                              .lease_id = "lease_1",
                              .speculative = false,
                              .detail = std::move(detail)};
  };
  tally.observe(event(exec::AttemptEventKind::rejected, "worker.a",
                      "insufficient_memory: task needs 2304 MiB"));
  tally.observe(event(exec::AttemptEventKind::rejected, "worker.a",
                      "memory_pressure: the worker is under warning memory pressure"));
  tally.observe(event(exec::AttemptEventKind::rejected, "worker.a",
                      "insufficient_memory: task needs 2304 MiB, again"));
  tally.observe(event(exec::AttemptEventKind::failed, "worker.b", "lost"));
  tally.observe(event(exec::AttemptEventKind::committed, "worker.b", ""));
  require(tally.declined("worker.a") == 3 && tally.declined("worker.b") == 0,
          "only rejections count, per executor");
  const std::string summary = tally.summary("asr.chunk_batch");
  require(summary.find("svp-builder: asr.chunk_batch: worker.a declined 3 lease(s): "
                       "insufficient_memory 2, memory_pressure 1; last: insufficient_memory: "
                       "task needs 2304 MiB, again\n") == 0 &&
              summary.find("worker.b") == std::string::npos,
          "one line per declining executor, by code, with the last reason: " + summary);
}

// A stage whose worker declines every lease runs on this Mac, and says so:
// the summary names the worker, how many leases it declined, and why.
void test_declined_leases_are_reported() {
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs;
  register_echo(registry, outputs);
  engine::VisionDispatchSetup setup = echo_setup(1);
  setup.workers = std::make_shared<DecliningWorkers>();
  setup.report = true;
  std::vector<exec::CommittedResult> results;
  std::string report;
  {
    const CapturedStderr captured;
    results = engine::run_subtasks({.task_type = kEchoType, .nodes = echo_nodes(4), .on_committed = {}},
                                   setup, registry, outputs);
    report = captured.text();
  }
  require(results.size() == 4, "every task commits on this Mac");
  for (const exec::CommittedResult& result : results) {
    require(result.executor_id == std::string("in-process.") + kEchoType,
            "the declining worker ran nothing");
  }
  require(report.find(std::string("svp-builder: ") + kEchoType +
                      ": worker.declining declined ") != std::string::npos &&
              report.find("insufficient_memory") != std::string::npos &&
              report.find("task needs 2304 MiB") != std::string::npos,
          "the stage reports the declined leases and their reason: " + report);
}

// --- oversized tasks and this Mac's memory ----------------------------------

constexpr std::uint64_t kMiB = 1024 * 1024;
// What the memory tests' slots were sized for, and an estimate above it.
constexpr std::uint64_t kCalibratedMb = 100;
constexpr std::uint64_t kOversizedMb = 1000;
// Bounds a wait on something a correct run always reaches.
constexpr std::chrono::seconds kMemoryTestLimit{20};

// While no oversized task runs, ordinary tasks never read memory, whatever
// runs; an oversized one reads it and is declined only beside other work.
void test_slot_memory_rules() {
  std::uint64_t free_mb = 0;
  std::size_t readings = 0;
  engine::LocalSlotMemory memory([&] {
    ++readings;
    return free_mb * kMiB;
  });
  {
    const auto first = memory.start(kCalibratedMb, kCalibratedMb);
    const auto second = memory.start(kCalibratedMb, kCalibratedMb);
    const auto sized_for_largest = memory.start(kOversizedMb, std::nullopt);
    require(first.reservation && second.reservation && sized_for_largest.reservation &&
                readings == 0 && memory.running_tasks() == 3,
            "ordinary tasks start with no memory free and no reading");
  }
  require(memory.running_tasks() == 0, "ended tasks leave nothing reserved");
  {
    const auto alone = memory.start(kOversizedMb, kCalibratedMb);
    require(alone.reservation.has_value(), "an oversized task alone always starts");
    const auto beside = memory.start(kCalibratedMb, kCalibratedMb);
    require(!beside.reservation && !beside.decline_reason.empty() && memory.running_tasks() == 1,
            "nothing that does not fit joins a running oversized task");
  }
  readings = 0;
  require(memory.start(kCalibratedMb, kCalibratedMb).reservation && readings == 0,
          "ordinary tasks read nothing again once the oversized task ended");

  free_mb = kCalibratedMb + kOversizedMb;
  {
    const auto small = memory.start(kCalibratedMb, kCalibratedMb);
    const auto fits = memory.start(kOversizedMb, kCalibratedMb);
    require(small.reservation && fits.reservation, "an oversized task that fits starts beside others");
  }
  free_mb -= 1;
  {
    const auto small = memory.start(kCalibratedMb, kCalibratedMb);
    require(!memory.start(kOversizedMb, kCalibratedMb).reservation,
            "an oversized task one MiB too large is declined");
  }

  // The running oversized task takes its memory: free memory falls by what it
  // holds, and that is not counted against the next task a second time.
  free_mb = kOversizedMb + kCalibratedMb;
  {
    const auto oversized = memory.start(kOversizedMb, kCalibratedMb);
    free_mb = kCalibratedMb;
    const auto fits = memory.start(kCalibratedMb, kCalibratedMb);
    require(fits.reservation.has_value(), "a task that fits beside a grown oversized task starts");
    require(!memory.start(kCalibratedMb, kCalibratedMb).reservation, "one more does not fit");
  }
  {
    const auto oversized = memory.start(kOversizedMb, kCalibratedMb);
    free_mb = 0;
    require(!memory.start(1, kCalibratedMb).reservation,
            "memory taken by something else on this Mac is not given out");
  }
  require(memory.running_tasks() == 0, "declined tasks reserve nothing");
}

// Oversized tasks asking at the same moment, none fitting beside another:
// exactly one starts.
void test_slot_memory_admits_one_of_two_at_once() {
  constexpr int kRounds = 200;
  for (int round = 0; round < kRounds; ++round) {
    engine::LocalSlotMemory memory([] { return kOversizedMb * kMiB; });
    std::atomic<int> ready{0};
    std::atomic<int> admitted{0};
    const auto ask = [&] {
      ++ready;
      while (ready < 2) std::this_thread::yield();
      const auto decision = memory.start(kOversizedMb, kCalibratedMb);
      if (decision.reservation) ++admitted;
      ++ready;
      while (ready < 4) std::this_thread::yield();
    };
    std::thread other(ask);
    ask();
    other.join();
    require(admitted == 1 && memory.running_tasks() == 0,
            "one of two oversized tasks asking at once starts");
  }
}

// Holds its leases until the test ends them.
class HeldExecutor final : public exec::Executor {
 public:
  std::string_view id() const override { return "held"; }
  std::size_t slots() const override { return 4; }
  void start(exec::ExecutorEvents& started) override { events = &started; }
  void assign(const exec::TaskSpec&, const exec::Lease&) override {}
  void cancel(std::string_view) override {}
  void lease_expired(std::string_view) override {}
  void stop() override {}
  exec::ExecutorEvents* events = nullptr;
};

class CountedEvents final : public exec::ExecutorEvents {
 public:
  void lease_heartbeat(std::string_view) override {}
  void attempt_finished(std::string_view, exec::AttemptOutput) override {}
  void attempt_failed(std::string_view, exec::AttemptFailureKind, std::string) override {}
  void attempt_rejected(std::string_view, std::string code, std::string) override {
    require(code == svp::builder::kInsufficientMemoryDecline, "declined for memory");
    ++declined;
  }
  int declined = 0;
};

// However an oversized task's lease ends, its hold on this Mac's other tasks
// ends with it.
void test_every_lease_end_gives_the_memory_back() {
  using End = std::function<void(engine::MemoryAdmittingExecutor&, HeldExecutor&)>;
  const std::string lease_id = "lease_oversized";
  const std::vector<std::pair<std::string, End>> ends{
      {"success", [&](auto&, auto& inner) { inner.events->attempt_finished(lease_id, {}); }},
      {"failure",
       [&](auto&, auto& inner) {
         inner.events->attempt_failed(lease_id, exec::AttemptFailureKind::executor_lost, "lost");
       }},
      {"rejection",
       [&](auto&, auto& inner) {
         inner.events->attempt_rejected(
             lease_id, std::string(svp::builder::kInsufficientMemoryDecline), "inner");
       }},
      {"cancellation", [&](auto& slots, auto&) { slots.cancel(lease_id); }},
      {"expiry", [&](auto& slots, auto&) { slots.lease_expired(lease_id); }},
      {"stop", [](auto& slots, auto&) { slots.stop(); }}};
  for (const auto& [name, end] : ends) {
    const auto memory = std::make_shared<engine::LocalSlotMemory>([] { return std::uint64_t{0}; });
    HeldExecutor inner;
    CountedEvents events;
    engine::MemoryAdmittingExecutor slots(inner, memory, kCalibratedMb);
    slots.start(events);
    exec::TaskSpec oversized = echo_nodes(1).front().spec;
    exec::TaskSpec ordinary = oversized;
    oversized.resources.est_peak_rss_mb = kOversizedMb;
    ordinary.resources.est_peak_rss_mb = kCalibratedMb;
    slots.assign(oversized, {.lease_id = lease_id, .attempt = 1});
    slots.assign(ordinary, {.lease_id = "lease_beside", .attempt = 1});
    require(events.declined == 1 && memory->running_tasks() == 1,
            name + ": an ordinary task is held back while the oversized one runs");
    end(slots, inner);
    require(memory->running_tasks() == 0, name + ": nothing stays reserved");
    const int declined = events.declined;
    slots.assign(ordinary, {.lease_id = "lease_after", .attempt = 1});
    require(events.declined == declined && memory->running_tasks() == 1,
            name + ": an ordinary task starts again");
  }
}

// Echo tasks that wait for what a test arranges, with a record of the order
// they ran in.
struct GatedEcho {
  std::mutex mutex;
  std::condition_variable changed;
  std::vector<std::string> finished;
  bool oversized_started = false;
  std::size_t readings = 0;
  // Called with `mutex` held, until it lets the task go on.
  std::function<bool(const exec::TaskSpec& spec)> may_finish = [](const auto&) { return true; };
  std::function<bool(const exec::TaskSpec& spec)> fails = [](const auto&) { return false; };

  static bool oversized(const exec::TaskSpec& spec) {
    return spec.resources.est_peak_rss_mb > kCalibratedMb;
  }

  void register_type(exec::TaskTypeRegistry& registry, engine::StageOutputAccess& outputs) {
    registry.register_type(exec::TaskTypeDefinition{
        .name = kEchoType,
        .version = 1,
        .validate_parameters = [](const nlohmann::json&) { return std::nullopt; },
        .execute = [this, &outputs](const exec::TaskSpec& spec, const exec::ResolvedInputs&,
                                    const exec::CancellationToken& cancellation) {
          bool failed = false;
          {
            std::unique_lock lock(mutex);
            if (oversized(spec)) oversized_started = true;
            changed.notify_all();
            const auto limit = std::chrono::steady_clock::now() + kMemoryTestLimit;
            while (!may_finish(spec) && !cancellation.requested()) {
              require(std::chrono::steady_clock::now() < limit, spec.task_id + " waited forever");
              changed.wait_for(lock, std::chrono::milliseconds(5));
            }
            failed = fails(spec);
            finished.push_back(spec.task_id);
            changed.notify_all();
          }
          exec::TaskResult result;
          result.task_id = spec.task_id;
          result.attempt = 1;
          result.execution.worker_session_id = "ws_unstamped";
          if (failed) {
            result.status = exec::TaskStatus::failed;
            result.error = exec::TaskError{.code = "test", .message = "asked to", .retryable = false};
          } else {
            result.status = exec::TaskStatus::succeeded;
            result.outputs = {outputs.put(bytes_of(spec.task_id), "text/plain", "echo")};
          }
          result.output_digest = exec::compute_output_digest(result.outputs);
          return result;
        }});
  }

  // Free memory no oversized task fits into beside another, counting how
  // often it is read.
  std::shared_ptr<engine::LocalSlotMemory> full_mac() {
    return std::make_shared<engine::LocalSlotMemory>([this] {
      const std::lock_guard lock(mutex);
      ++readings;
      changed.notify_all();
      return kOversizedMb * kMiB;
    });
  }
};

std::vector<exec::TaskNode> sized_nodes(std::size_t count, std::optional<std::size_t> oversized) {
  std::vector<exec::TaskNode> nodes = echo_nodes(count);
  for (std::size_t index = 0; index < count; ++index) {
    nodes[index].spec.resources.est_peak_rss_mb = index == oversized ? kOversizedMb : kCalibratedMb;
  }
  return nodes;
}

engine::VisionDispatchSetup memory_setup(std::size_t slots,
                                         std::shared_ptr<engine::LocalSlotMemory> memory) {
  engine::VisionDispatchSetup setup = echo_setup(slots);
  setup.capacity[kEchoType].calibrated_peak_rss_mb = kCalibratedMb;
  setup.slot_memory = std::move(memory);
  setup.participation = std::make_shared<svp::builder::BuildParticipation>();
  return setup;
}

void require_results_of(const std::vector<exec::TaskNode>& nodes,
                        const std::vector<exec::CommittedResult>& results,
                        const std::string& what) {
  require(results.size() == nodes.size(), what + ": every task commits");
  for (std::size_t index = 0; index < nodes.size(); ++index) {
    require(results[index].result.task_id == nodes[index].spec.task_id &&
                results[index].payloads.front() == bytes_of(nodes[index].spec.task_id),
            what + ": results keep their order and bytes");
  }
}

// An oversized task is declined while its stage's other tasks keep every
// slot but one busy, then runs: more declines than a task has attempts cost
// no retry, and the run report counts them.
void test_declined_oversized_task_runs_in_the_end() {
  constexpr std::size_t kTasks = 13;
  constexpr std::size_t kOversizedIndex = 1;
  for (const std::size_t slots : {1U, 2U, 4U}) {
    const std::string what = std::to_string(slots) + " slot(s)";
    GatedEcho echo;
    const std::vector<exec::TaskNode> nodes = sized_nodes(kTasks, kOversizedIndex);
    // With several slots each ordinary task ends only after one more decline
    // than the last, so the oversized task is asked about between any two,
    // until it has started.
    echo.may_finish = [&](const exec::TaskSpec& spec) {
      return slots == 1 || GatedEcho::oversized(spec) || echo.oversized_started ||
             echo.readings > echo.finished.size();
    };
    exec::TaskTypeRegistry registry;
    engine::StageOutputAccess outputs;
    echo.register_type(registry, outputs);
    const auto memory = echo.full_mac();
    const engine::VisionDispatchSetup setup = memory_setup(slots, memory);
    const auto results = engine::run_subtasks(
        {.task_type = kEchoType, .nodes = nodes, .on_committed = {}}, setup, registry, outputs);
    require_results_of(nodes, results, what);
    const auto this_mac = setup.participation->macs().front();
    require(this_mac.failed_attempts == 0 && this_mac.tasks_committed == kTasks,
            what + ": declines are not failures");
    require(memory->running_tasks() == 0, what + ": nothing stays reserved");
    if (slots == 1) {
      require(this_mac.declined_leases == 0, what + ": one slot never runs two tasks");
    } else {
      require(this_mac.declined_leases > 0, what + ": the report counts the declines");
    }
    if (slots == 4) {
      require(this_mac.declined_leases > exec::kDefaultMaxAttempts &&
                  echo.finished.back() == nodes[kOversizedIndex].spec.task_id,
              what + ": it runs last, after more declines than a task has attempts");
    }
  }
}

// Ordinary tasks are held back while the oversized one runs, and all run
// after it.
void test_running_oversized_task_holds_back_what_does_not_fit() {
  GatedEcho echo;
  const std::vector<exec::TaskNode> nodes = sized_nodes(6, 0);
  // The oversized task, first, ends once the others were declined.
  echo.may_finish = [&](const exec::TaskSpec& spec) {
    return !GatedEcho::oversized(spec) || echo.readings > 1;
  };
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs;
  echo.register_type(registry, outputs);
  const auto memory = echo.full_mac();
  const engine::VisionDispatchSetup setup = memory_setup(4, memory);
  const auto results = engine::run_subtasks(
      {.task_type = kEchoType, .nodes = nodes, .on_committed = {}}, setup, registry, outputs);
  require_results_of(nodes, results, "held back");
  require(echo.finished.front() == nodes.front().spec.task_id &&
              setup.participation->macs().front().declined_leases > 0 &&
              memory->running_tasks() == 0,
          "nothing ran beside the oversized task");
}

// A build without oversized tasks reads no memory and declines nothing.
void test_ordinary_stage_reads_no_memory() {
  GatedEcho echo;
  const std::vector<exec::TaskNode> nodes = sized_nodes(12, std::nullopt);
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs;
  echo.register_type(registry, outputs);
  const engine::VisionDispatchSetup setup = memory_setup(4, echo.full_mac());
  const auto results = engine::run_subtasks(
      {.task_type = kEchoType, .nodes = nodes, .on_committed = {}}, setup, registry, outputs);
  require_results_of(nodes, results, "ordinary");
  require(echo.readings == 0 && setup.participation->macs().front().declined_leases == 0,
          "an ordinary stage takes the path it always has");
}

// A text up to the length the estimate's base covers, as every ordinary
// transcript chunk is, is not oversized on this Mac; a longer one is.
void test_ordinary_texts_are_not_oversized() {
  const std::uint64_t calibrated =
      svp::builder::calibration::dispatched_task_peak_rss_mb(tasks::kEmbedTextBatchTaskType);
  require(tasks::embed_text_batch_estimated_peak_mb(tasks::kEmbedTextBatchBaseTokens) <= calibrated &&
              tasks::embed_text_batch_estimated_peak_mb(tasks::kEmbedTextBatchBaseTokens + 1) >
                  calibrated,
          "the calibrated slots allow for ordinary texts");
}

// Two stages with a scheduler each share this Mac's memory: one stage's
// oversized task waits for the other's tasks, and then runs.
void test_two_stages_share_this_macs_memory() {
  GatedEcho small;
  GatedEcho oversized;
  const auto memory = oversized.full_mac();
  const std::vector<exec::TaskNode> small_nodes = sized_nodes(4, std::nullopt);
  const std::vector<exec::TaskNode> oversized_nodes = sized_nodes(1, 0);
  // The other stage works until the oversized task was declined beside it.
  small.may_finish = [&](const exec::TaskSpec&) {
    const std::lock_guard lock(oversized.mutex);
    return oversized.readings > 0;
  };
  const auto run = [&](GatedEcho& echo, const std::vector<exec::TaskNode>& nodes,
                       const engine::VisionDispatchSetup& setup) {
    exec::TaskTypeRegistry registry;
    engine::StageOutputAccess outputs;
    echo.register_type(registry, outputs);
    require_results_of(nodes,
                       engine::run_subtasks(
                           {.task_type = kEchoType, .nodes = nodes, .on_committed = {}}, setup,
                           registry, outputs),
                       "two stages");
  };
  const engine::VisionDispatchSetup small_setup = memory_setup(2, memory);
  const engine::VisionDispatchSetup oversized_setup = memory_setup(1, memory);
  std::thread other([&] { run(small, small_nodes, small_setup); });
  while (memory->running_tasks() == 0) std::this_thread::yield();
  run(oversized, oversized_nodes, oversized_setup);
  other.join();
  require(oversized_setup.participation->macs().front().declined_leases > 0 &&
              memory->running_tasks() == 0,
          "the oversized task waited for the other stage");
}

// The other way round: a stage whose every task is declined beside another
// stage's oversized task waits, and runs once that task ends.
void test_stage_held_back_by_another_stage_runs_after_it() {
  GatedEcho echo;
  const std::vector<exec::TaskNode> nodes = sized_nodes(3, std::nullopt);
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs;
  echo.register_type(registry, outputs);
  const auto memory = echo.full_mac();
  auto other_stage = std::make_optional(memory->start(kOversizedMb, kCalibratedMb));
  const std::size_t readings_before = echo.readings;
  std::thread end_other_stage([&] {
    {
      std::unique_lock lock(echo.mutex);
      require(echo.changed.wait_for(lock, kMemoryTestLimit,
                                    [&] { return echo.readings > readings_before; }),
              "the stage asked for memory");
      require(echo.finished.empty(), "nothing ran beside the oversized task");
    }
    other_stage.reset();
  });
  const engine::VisionDispatchSetup setup = memory_setup(2, memory);
  const auto results = engine::run_subtasks(
      {.task_type = kEchoType, .nodes = nodes, .on_committed = {}}, setup, registry, outputs);
  end_other_stage.join();
  require_results_of(nodes, results, "held back by another stage");
  require(setup.participation->macs().front().declined_leases > 0 && memory->running_tasks() == 0,
          "the stage waited for the other stage's task");
}

// One worker that runs whatever it is given.
class RunningWorkers final : public svp::builder::DispatchedWorkerExecutors {
 public:
  RunningWorkers(const exec::TaskTypeRegistry& registry, exec::TaskArtifactAccess& artifacts)
      : registry_(registry), artifacts_(artifacts) {}
  std::vector<std::unique_ptr<exec::Executor>> make(std::string_view) override {
    std::vector<std::unique_ptr<exec::Executor>> executors;
    executors.push_back(std::make_unique<exec::InProcessExecutor>(
        registry_, artifacts_,
        exec::InProcessExecutorOptions{.executor_id = "worker.running",
                                       .threads = 1,
                                       .worker_session_id = "ws_worker",
                                       .runtime_id = {}}));
    return executors;
  }

 private:
  const exec::TaskTypeRegistry& registry_;
  exec::TaskArtifactAccess& artifacts_;
};

// An oversized task this Mac never has room for runs on a worker, with the
// result it would have had here.
void test_worker_takes_a_declined_task() {
  GatedEcho echo;
  const std::vector<exec::TaskNode> nodes = sized_nodes(1, 0);
  exec::TaskTypeRegistry registry;
  engine::StageOutputAccess outputs;
  echo.register_type(registry, outputs);
  const auto memory = echo.full_mac();
  const auto occupied = memory->start(kCalibratedMb, kCalibratedMb);
  engine::VisionDispatchSetup setup = memory_setup(1, memory);
  setup.workers = std::make_shared<RunningWorkers>(registry, outputs);
  const auto results = engine::run_subtasks(
      {.task_type = kEchoType, .nodes = nodes, .on_committed = {}}, setup, registry, outputs);
  require_results_of(nodes, results, "worker");
  require(results.front().executor_id == "worker.running" && echo.readings > 0 &&
              memory->running_tasks() == 1,
          "the declined task ran on the worker and reserved nothing here");
}

// A run cancelled, or failed by another task, while an oversized task waits
// ends at once and leaves nothing reserved.
void test_stopping_while_an_oversized_task_waits() {
  for (const bool cancelled : {true, false}) {
    GatedEcho echo;
    const std::vector<exec::TaskNode> nodes = sized_nodes(2, 1);
    exec::CancellationToken cancellation;
    echo.may_finish = [&](const exec::TaskSpec&) {
      if (echo.readings == 0) return false;
      if (cancelled) cancellation.request();
      return !cancelled;
    };
    echo.fails = [](const exec::TaskSpec& spec) { return !GatedEcho::oversized(spec); };
    exec::TaskTypeRegistry registry;
    engine::StageOutputAccess outputs;
    echo.register_type(registry, outputs);
    const auto memory = echo.full_mac();
    engine::VisionDispatchSetup setup = memory_setup(2, memory);
    setup.cancellation = &cancellation;
    bool threw = false;
    try {
      (void)engine::run_subtasks({.task_type = kEchoType, .nodes = nodes, .on_committed = {}},
                                 setup, registry, outputs);
    } catch (const vision::DispatchedWorkError&) {
      threw = true;
    }
    require(threw && memory->running_tasks() == 0,
            std::string(cancelled ? "cancelled" : "failed") +
                ": the run ends and leaves nothing reserved");
  }
}

svp::exec::TaskModelRef test_model_ref(const std::string& id) {
  exec::Blake3Digest digest{};
  digest.fill(0x2a);
  return {.model_id = id,
          .model_bundle_id = id + "@test+blake3_" + exec::blake3_hex(digest).substr(0, 12),
          .bundle_blake3 = digest};
}

// `workers sync` measures every type a build dispatches, on the build's own
// terms: OCR, each vision type, tracking windows at the default quality, and
// each audio type, with diarize.window (which loads sherpa-onnx in this
// process) after every measurement that loads ONNX Runtime models.
void test_calibration_steps_cover_every_dispatched_type() {
  namespace calibration = svp::builder::calibration;
  namespace audio_tasks = svp::audio::tasks;
  require(calibration::calibrated_tracking_qualities() ==
              std::vector<vision::VisualTrackingQuality>{vision::kDefaultVisualTrackingQuality},
          "tracking is measured at the default build's quality");

  svp::builder::DistributedVisionWork vision;
  vision.evidence_crops = true;
  const vision::DispatchedModel model{.model_id = "model",
                                      .execution_provider = "cpu",
                                      .threads = {.intra_op = 2, .inter_op = 1}};
  vision.text_embeddings = svp::builder::DistributedOnnxWork{test_model_ref("text"), model};
  vision.keyframe_embeddings = svp::builder::DistributedOnnxWork{test_model_ref("frame"), model};
  vision.depth = svp::builder::DistributedOnnxWork{test_model_ref("depth"), model};
  svp::builder::DistributedAudioWork audio;
  audio.asr_model_refs = {test_model_ref("whisper"), test_model_ref("vad")};
  audio.diarization_model_ref = test_model_ref("sherpa");

  const std::vector<calibration::CalibrationStep> steps = calibration::calibration_steps(
      vision, audio, calibration::calibrated_tracking_qualities());
  std::vector<std::string> types;
  for (const calibration::CalibrationStep& step : steps) {
    types.push_back(step.task_type);
  }
  const auto covers = [&](const std::string& type) {
    return std::find(types.begin(), types.end(), type) != types.end();
  };
  require(steps.front().kind == calibration::CalibrationKind::ocr &&
              steps.front().task_type == tasks::kOcrFrameBatchTaskType,
          "OCR first");
  for (const std::string& type : calibration::dispatched_task_types(vision)) {
    require(covers(type), "every dispatched vision type is measured: " + type);
  }
  for (const std::string& type : calibration::audio_task_types(audio)) {
    require(covers(type), "every dispatched audio type is measured: " + type);
  }
  const auto tracking = std::find_if(steps.begin(), steps.end(), [](const auto& step) {
    return step.kind == calibration::CalibrationKind::tracking;
  });
  require(tracking != steps.end() && tracking->task_type == tasks::kTrackWindowTaskType &&
              tracking->tracking_quality == vision::kDefaultVisualTrackingQuality,
          "tracking windows are measured");
  require(types.size() == 1 + calibration::dispatched_task_types(vision).size() + 1 +
                              calibration::audio_task_types(audio).size(),
          "each type once");
  require(steps.back().task_type == audio_tasks::kDiarizeWindowTaskType,
          "diarize.window is measured last");

  audio.diarization_model_ref.reset();
  const std::vector<calibration::CalibrationStep> no_windows =
      calibration::calibration_steps(vision, audio, {});
  require(no_windows.back().task_type == audio_tasks::kAsrChunkBatchTaskType &&
              std::none_of(no_windows.begin(), no_windows.end(),
                           [](const auto& step) {
                             return step.kind == calibration::CalibrationKind::tracking ||
                                    step.task_type == audio_tasks::kDiarizeWindowTaskType;
                           }),
          "a type the build does not dispatch is not measured");
}

// The audio work `workers sync` measures is the audio work a build with
// audio dispatches: it follows the model cache and the thread plan only.
void test_planned_audio_models() {
  const std::filesystem::path empty =
      std::filesystem::temp_directory_path() / "svp-dispatch-empty-audio-model-cache";
  std::filesystem::create_directories(empty);
  svp::models::ThreadPlan plan;
  plan.whisper.decode = 2;
  plan.whisper.vad = 1;
  plan.forced_alignment = {.intra_op = 2, .inter_op = 1};
  plan.sherpa.segmentation = 1;
  plan.sherpa.embedding = 1;
  const svp::builder::DistributedAudioWork none = engine::plan_distributed_audio_models(empty, plan);
  require(none.asr_model_refs.empty() && !none.diarization_model_ref,
          "audio models missing from the cache are not dispatched");
  std::filesystem::remove_all(empty);
  require(engine::plan_distributed_audio_models({}, plan).asr_model_refs.empty(),
          "no model cache, no audio dispatch");

  // Needs a real model cache; CI points SVP_MODEL_CACHE_ROOT at a directory
  // with no model assets.
  const char* cache = std::getenv("SVP_MODEL_CACHE_ROOT");
  std::error_code error;
  if (cache == nullptr || *cache == '\0' || !std::filesystem::is_directory(cache, error) ||
      std::filesystem::is_empty(cache, error)) {
    return;
  }
  const svp::builder::DistributedAudioWork all = engine::plan_distributed_audio_models(cache, plan);
  require(all.asr_model_refs.size() >= 2 && all.diarization_model_ref,
          "every cached audio model is dispatched");
  plan.whisper.decode = 0;  // left to each Mac
  plan.sherpa.embedding = 0;
  const svp::builder::DistributedAudioWork host_chosen =
      engine::plan_distributed_audio_models(cache, plan);
  require(host_chosen.asr_model_refs.empty() && !host_chosen.diarization_model_ref,
          "host-chosen thread counts are not dispatched");
}

// An install prefix (bin/svp-builder) whose runtime bundle's components.json
// lists the sherpa-onnx library, written to disk only when `with_library`.
struct SherpaBundlePrefix {
  std::filesystem::path root;

  explicit SherpaBundlePrefix(bool with_library) {
    root = std::filesystem::temp_directory_path() /
           ("svp-sherpa-naming-" + std::to_string(::getpid()) + "-" +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    write(executable(), "builder");
    if (with_library) {
      write(library(), "sherpa library bytes");
    }
    const nlohmann::json components = {
        {"schema", "svp.runtime.components/1"},
        {"arch", "arm64"},
        {"macos_deployment_target", "15.0"},
        {"components",
         {{{"component", "sherpa-onnx"},
           {"files",
            {{{"path", "lib/libsherpa-onnx-c-api.dylib"},
              {"blake3", "blake3:" + std::string(64, 'a')},
              {"size_bytes", 20}}}}}}},
        {"support_files", nlohmann::json::array()}};
    write(root / "libexec/svp/runtime/components.json", components.dump(2));
  }
  ~SherpaBundlePrefix() {
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
  }
  std::filesystem::path executable() const { return root / "bin/svp-builder"; }
  std::filesystem::path library() const {
    return root / "libexec/svp/runtime/lib/libsherpa-onnx-c-api.dylib";
  }

 private:
  static void write(const std::filesystem::path& path, const std::string& text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
  }
};

// SHERPA_ONNX_LIB_PATH unset for one scope, restored after.
class WithoutSherpaEnvironment {
 public:
  WithoutSherpaEnvironment() {
    if (const char* value = std::getenv(kVariable)) previous_ = value;
    ::unsetenv(kVariable);
  }
  ~WithoutSherpaEnvironment() {
    if (previous_) ::setenv(kVariable, previous_->c_str(), 1);
  }

 private:
  static constexpr const char* kVariable = "SHERPA_ONNX_LIB_PATH";
  std::optional<std::string> previous_;
};

svp::builder::calibration::AudioCalibrationSetup diarizing_audio_setup() {
  svp::builder::calibration::AudioCalibrationSetup setup;
  setup.audio.asr_model_refs = {test_model_ref("whisper"), test_model_ref("vad")};
  setup.audio.diarization_model_ref = test_model_ref("sherpa");
  return setup;
}

// `workers sync` names the diarization library as a build does; a bundle
// that lists the library but lacks it skips diarize.window, with the reason,
// and every other type is still measured instead of the command failing.
void test_broken_bundled_sherpa_skips_only_diarization() {
  namespace calibration = svp::builder::calibration;
  const WithoutSherpaEnvironment environment;
  {
    const SherpaBundlePrefix broken(false);
    calibration::AudioCalibrationSetup setup = diarizing_audio_setup();
    std::optional<std::string> skipped;
    bool threw = false;
    try {
      skipped = calibration::name_diarization_library(setup, broken.executable());
    } catch (...) {
      threw = true;
    }
    require(!threw, "a broken bundled library never fails the calibration");
    require(skipped && skipped->starts_with("diarize.window: ") &&
                skipped->find("lib/libsherpa-onnx-c-api.dylib") != std::string::npos,
            "the skip names diarize.window and why: " + skipped.value_or("(none)"));
    require(!setup.audio.diarization_model_ref && setup.sherpa_library.empty() &&
                setup.audio.asr_model_refs.size() == 2,
            "only diarization is dropped");

    svp::builder::DistributedVisionWork vision;
    vision.evidence_crops = true;
    const std::vector<calibration::CalibrationStep> steps = calibration::calibration_steps(
        vision, setup.audio, calibration::calibrated_tracking_qualities());
    const auto has = [&](std::string_view type) {
      return std::any_of(steps.begin(), steps.end(),
                         [&](const auto& step) { return step.task_type == type; });
    };
    require(has(tasks::kOcrFrameBatchTaskType) && has(tasks::kOcrCropBatchTaskType) &&
                has(svp::audio::tasks::kAsrChunkBatchTaskType) &&
                !has(svp::audio::tasks::kDiarizeWindowTaskType),
            "OCR, vision, and ASR are still measured; diarize.window is not");
  }
  {
    const SherpaBundlePrefix installed(true);
    calibration::AudioCalibrationSetup setup = diarizing_audio_setup();
    require(!calibration::name_diarization_library(setup, installed.executable()) &&
                setup.audio.diarization_model_ref,
            "an installed bundled library is used");
    const std::string expected =
        svp::exec::blake3_prefixed(svp::exec::blake3_digest(std::string("sherpa library bytes")));
    require(setup.sherpa_library == expected,
            "the bundle's library is named by its bytes: " + setup.sherpa_library);
    svp::audio::set_sherpa_bundled_lib_path({});
  }
  calibration::AudioCalibrationSetup no_diarization;
  require(!calibration::name_diarization_library(no_diarization, "/nonexistent/bin/svp-builder"),
          "a setup without diarization has nothing to name");
}

}  // namespace

int main() {
  test_lost_worker_tasks_run_here();
  test_undeliverable_runs_fail();
  test_dispatchers_hand_back_unplanned_work();
  test_dispatcher_failures_fail_the_build();
  test_dispatched_outputs_are_released();
  test_declined_lease_tally();
  test_declined_leases_are_reported();
  test_slot_memory_rules();
  test_slot_memory_admits_one_of_two_at_once();
  test_every_lease_end_gives_the_memory_back();
  test_declined_oversized_task_runs_in_the_end();
  test_running_oversized_task_holds_back_what_does_not_fit();
  test_ordinary_stage_reads_no_memory();
  test_ordinary_texts_are_not_oversized();
  test_two_stages_share_this_macs_memory();
  test_stage_held_back_by_another_stage_runs_after_it();
  test_worker_takes_a_declined_task();
  test_stopping_while_an_oversized_task_waits();
  test_calibration_steps_cover_every_dispatched_type();
  test_planned_audio_models();
  test_broken_bundled_sherpa_skips_only_diarization();
  test_dispatched_calibration_graph();
  test_planned_vision_work();
  std::cout << "dispatched work tests passed\n";
  return 0;
}
