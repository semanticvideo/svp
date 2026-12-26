// The worker agent's session (plan §4.3, §4.4) end to end over a socket
// pair: HELLO refusal on an OS mismatch, runtime push and verification, a
// toy task run by a session process spawned from the pushed runtime, memory
// admission, model bundle push with lock verification, cleanup, BLOB_RELEASE
// (released blobs deleted once no coordinator claims them), and the cache's
// size budget.
//
//   svp-exec-worker-agent-session-tests <svp-exec-test-worker>

#include "svp/exec/lease_frames.hpp"
#include "svp/exec/task_frames.hpp"
#include "svp/exec/worker/agent_session.hpp"
#include "svp/exec/worker/coordinator_session.hpp"
#include "svp/exec/worker/fleet_member_messages.hpp"
#include "svp/exec/worker/stay_awake.hpp"
#include "svp/exec/worker/runtime_source.hpp"
#include "svp/exec/worker/session_process.hpp"
#include "svp/exec/worker/transfer_messages.hpp"
#include "toy_tasks.hpp"
#include "worker_test_support.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <unistd.h>

#include <atomic>
#include <csignal>
#include <fstream>
#include <thread>

namespace {

using namespace svp::exec;
using namespace svp::exec::worker;
using namespace svp::exec::worker::test;
namespace fs = std::filesystem;

constexpr std::uint64_t kGiB = 1ULL << 30;

fs::path g_test_worker;

class AgentHarness {
 public:
  explicit AgentHarness(SlotSharing::LocalLoad local_load = {}, std::string coordinator_id = {},
                        CachePolicy cache_policy = {},
                        std::chrono::milliseconds session_linger = std::chrono::milliseconds{0})
      : scratch_("svp-agent-session") {
    core_ = std::make_unique<AgentCore>(AgentCoreOptions{
        .layout = WorkerLayout{.root = scratch_.path / "Worker"},
        .host = detect_host_facts(),
        .admission = {},
        .agent_runtime_id = std::nullopt,
        .shutdown_grace = std::chrono::milliseconds{2'000},
        .frame_limits = {},
        .cache_policy = cache_policy,
        .session_linger = session_linger,
        .sample_memory =
            [this] {
              return MemorySnapshot{.available_bytes = available_.load(),
                                    .pressure = MemoryPressure::normal};
            },
        .launcher = {},
        .local_load = std::move(local_load)});
    // The reserve grows with this Mac's memory, so ample room is counted past it.
    available_ = core_->ledger().reserve_bytes() + kAmpleRoom;
    agent_ = std::thread([this, coordinator_id = std::move(coordinator_id)] {
      end_ = serve_agent_session(*core_, *channel_.right_reader, *channel_.right_writer,
                                 "ws-test-" + std::to_string(++sessions_),
                                 [this] { ::shutdown(channel_.fds[1], SHUT_RDWR); },
                                 coordinator_id);
    });
  }

  ~AgentHarness() { finish(); }

  WorkerSessionClient client() {
    return WorkerSessionClient(*channel_.left_reader, *channel_.left_writer);
  }
  FrameReader& reader() { return *channel_.left_reader; }
  FrameWriter& writer() { return *channel_.left_writer; }
  AgentCore& core() { return *core_; }
  const fs::path& scratch() const { return scratch_.path; }
  void set_available(std::uint64_t bytes) { available_ = bytes; }

  AgentSessionEnd finish() {
    if (agent_.joinable()) {
      channel_.close_left();
      agent_.join();
    }
    return end_;
  }
  // Waits for the agent to end the session on its own.
  AgentSessionEnd wait() {
    if (agent_.joinable()) {
      agent_.join();
    }
    return end_;
  }

 private:
  TemporaryDirectory scratch_;
  std::unique_ptr<AgentCore> core_;
  FrameChannel channel_;
  // Free memory past the reserve that every scenario's tasks fit in unless
  // it sets its own.
  static constexpr std::uint64_t kAmpleRoom = 64 * kGiB;
  std::atomic<std::uint64_t> available_{0};
  std::thread agent_;
  AgentSessionEnd end_ = AgentSessionEnd::protocol_error;
  inline static std::atomic<int> sessions_{0};
};

// Another session on an existing agent's core, from `coordinator`.
class CoreSession {
 public:
  CoreSession(AgentCore& core, std::string coordinator) {
    static std::atomic<int> sessions{0};
    agent_ = std::thread([this, &core, coordinator = std::move(coordinator)] {
      end_ = serve_agent_session(core, *channel_.right_reader, *channel_.right_writer,
                                 "ws-extra-" + std::to_string(++sessions),
                                 [this] { ::shutdown(channel_.fds[1], SHUT_RDWR); }, coordinator);
    });
  }
  ~CoreSession() {
    if (agent_.joinable()) {
      channel_.close_left();
      agent_.join();
    }
  }
  WorkerSessionClient client() {
    return WorkerSessionClient(*channel_.left_reader, *channel_.left_writer);
  }
  // Waits for the agent to end the session on its own (after SHUTDOWN).
  AgentSessionEnd wait() {
    if (agent_.joinable()) {
      agent_.join();
    }
    return end_;
  }

 private:
  FrameChannel channel_;
  std::thread agent_;
  AgentSessionEnd end_ = AgentSessionEnd::protocol_error;
};

CoordinatorRuntime toy_runtime() {
  return single_program_runtime(g_test_worker, "svp-exec-test-worker",
                                "test stand-in for svp-builder");
}

CoordinatorHello hello_for(const CoordinatorRuntime& runtime) {
  return make_coordinator_hello(runtime, fixed_thread_plan(), std::nullopt);
}

TaskSpec toy_spec(const std::string& task_id, std::uint64_t seed) {
  return svp::exec::test::make_toy_node(svp::exec::test::ToyTask{
                                            .task_id = task_id,
                                            .seed = seed,
                                            .order_key = {.lane = "alpha", .ordinals = {seed}}})
      .spec;
}

Lease lease(const std::string& id) {
  return Lease{.lease_id = id,
               .attempt = 1,
               .duration = std::chrono::milliseconds{30'000},
               .heartbeat_interval = std::chrono::milliseconds{500}};
}

// The next frame that is not a HEARTBEAT.
Frame next_reply(FrameReader& reader) {
  while (true) {
    std::optional<Frame> frame = reader.read();
    expect(frame.has_value(), "the agent answered");
    if (frame->type != MessageType::heartbeat) {
      return std::move(*frame);
    }
  }
}

std::size_t entries(const fs::path& directory) {
  std::error_code error;
  std::size_t count = 0;
  for (auto it = fs::directory_iterator(directory, error); !error && it != fs::directory_iterator();
       it.increment(error)) {
    ++count;
  }
  return count;
}

// A session of an agent whose core reports fleet state and stores issued
// member keys, from `coordinator` ("" for an unproven one).
struct FleetAgent {
  TemporaryDirectory scratch{"svp-agent-fleet"};
  std::mutex mutex;
  std::vector<std::pair<std::string, std::vector<std::byte>>> stored;
  bool member = false;
  std::unique_ptr<AgentCore> core;

  FleetAgent() {
    core = std::make_unique<AgentCore>(AgentCoreOptions{
        .layout = WorkerLayout{.root = scratch.path / "Worker"},
        .host = detect_host_facts(),
        // No linger: later tests count this process's assertions.
        .session_linger = std::chrono::milliseconds{0},
        .fleet_state =
            [this] {
              const std::lock_guard lock(mutex);
              return std::optional<FleetJoinState>(
                  FleetJoinState{.fleet_id = "svpf-0123456789abcdef01234567",
                                 .join_id = "svpj-0123456789abcdef01234567",
                                 .member = member});
            },
        .store_member_key =
            [this](const std::string& join_id, const std::vector<std::byte>& key) {
              const std::lock_guard lock(mutex);
              if (join_id != "svpj-0123456789abcdef01234567") {
                return std::string("not this worker's join id");
              }
              stored.emplace_back(join_id, key);
              member = true;
              return std::string();
            }});
  }

  // Runs one session: HELLO, then FLEET_MEMBER when the ACK asks for it.
  std::string issue(const std::string& coordinator, const std::string& join_id) {
    FrameChannel channel;
    std::thread agent([&] {
      (void)serve_agent_session(*core, *channel.right_reader, *channel.right_writer, "ws-fleet",
                                [&] { ::shutdown(channel.fds[1], SHUT_RDWR); }, coordinator);
    });
    WorkerSessionClient client(*channel.left_reader, *channel.left_writer);
    std::string outcome;
    try {
      const WorkerHelloAck ack = client.hello(hello_for(toy_runtime()));
      if (!worker_needs_member_key(ack, "svpf-0123456789abcdef01234567")) {
        outcome = "not needed";
      } else {
        client.issue_member_key(join_id, std::vector<std::byte>(32, std::byte{5}));
        outcome = "stored";
      }
      client.shutdown();
    } catch (const WorkerError& error) {
      outcome = std::string("refused: ") + error.what();
    }
    channel.close_left();
    agent.join();
    return outcome;
  }
};

void test_member_key_is_issued_over_a_proven_session() {
  FleetAgent agent;
  const std::string unproven = agent.issue({}, "svpj-0123456789abcdef01234567");
  expect(unproven.find("proven") != std::string::npos,
         "an unproven session cannot set a member key: " + unproven);
  const std::string wrong = agent.issue("svpw-a", "svpj-ffffffffffffffffffffffff");
  expect(wrong.find("not this worker's join id") != std::string::npos,
         "a key for another join id is refused: " + wrong);
  expect(agent.issue("svpw-a", "svpj-0123456789abcdef01234567") == "stored",
         "a proven coordinator issues the member key");
  expect(agent.stored.size() == 1 && agent.stored.front().second.size() == 32, "it was stored");
  expect(agent.issue("svpw-a", "svpj-0123456789abcdef01234567") == "not needed",
         "a member is not issued it again");
}

void test_os_mismatch_refuses_the_session() {
  AgentHarness agent;
  CoordinatorHello hello = hello_for(toy_runtime());
  hello.host.os.product_version = "0.0";
  WorkerSessionClient client = agent.client();
  try {
    (void)client.hello(hello);
    throw std::runtime_error("HELLO from another macOS version was accepted");
  } catch (const WorkerError& error) {
    expect(error.code() == WorkerErrorCode::refused, "refused");
    expect(std::string(error.what()).find("os_mismatch") != std::string::npos,
           std::string("names os_mismatch: ") + error.what());
  }
  expect(agent.wait() == AgentSessionEnd::refused, "the agent ends a refused session");
}

void test_pushed_runtime_runs_a_toy_task() {
  AgentHarness agent;
  const CoordinatorRuntime runtime = toy_runtime();
  WorkerSessionClient client = agent.client();
  const WorkerHelloAck ack = client.hello(hello_for(runtime));
  expect(!ack.runtime_present, "the worker starts without the runtime");
  expect(ack.host.logical_cpus > 0 && ack.memory_reserve_bytes > 0,
         "HELLO_ACK carries what calibration needs");
  TransferStats stats;
  client.ensure_runtime(runtime, stats);
  expect(stats.runtime_pushed && stats.blobs_sent == 2, "program and manifest sent");
  expect(agent.core().runtimes().has(runtime.runtime_id), "runtime installed");
  agent.core().runtimes().verify(runtime.runtime_id);
  TransferStats again;
  client.ensure_runtime(runtime, again);
  expect(!again.runtime_pushed && again.bytes_sent == 0, "an installed runtime is not resent");

  const TaskSpec spec = toy_spec("task.toy.a_000", 7);
  agent.writer().write(make_leased_assign_frame(spec, lease("lease-1")));
  const Frame reply = next_reply(agent.reader());
  expect(reply.type == MessageType::result, "the task produced a RESULT");
  const TaskResult result = task_result_from_result_frame(reply);
  expect(result.status == TaskStatus::succeeded, "toy task succeeded");
  expect(result.execution.runtime_id == runtime.runtime_id, "result names the pushed runtime");
  expect(svp::exec::test::to_text(reply.payloads.front()) ==
             svp::exec::test::toy_expected_output("task.toy.a_000", 7),
         "output is the toy task's expected bytes");
  expect(entries(agent.core().layout().sessions()) == 1, "session scratch exists while running");
  client.shutdown();
  expect(agent.wait() == AgentSessionEnd::shutdown, "SHUTDOWN ends the session");
  expect(entries(agent.core().layout().sessions()) == 0, "session scratch removed");
}

void test_admission_rejects_a_task_that_does_not_fit() {
  AgentHarness agent;
  const CoordinatorRuntime runtime = toy_runtime();
  WorkerSessionClient client = agent.client();
  (void)client.hello(hello_for(runtime));
  TransferStats stats;
  client.ensure_runtime(runtime, stats);
  // The reserve grows with this Mac's memory, so room is measured past it:
  // a fixed amount would leave nothing free on a Mac with more memory.
  agent.set_available(agent.core().ledger().reserve_bytes() + 3 * kGiB);
  TaskSpec big = toy_spec("task.toy.a_001", 8);
  big.resources.est_peak_rss_mb = 4096;
  agent.writer().write(make_leased_assign_frame(big, lease("lease-big")));
  const Frame reply = next_reply(agent.reader());
  expect(reply.type == MessageType::reject, "REJECT");
  const LeaseRejection rejection = lease_rejection_from_frame(reply);
  expect(rejection.lease_id == "lease-big" && rejection.code == kRejectInsufficientMemory,
         "insufficient_memory for that lease");
  expect(agent.core().ledger().committed_bytes() == 0, "nothing admitted");

  const TaskSpec small = toy_spec("task.toy.a_002", 9);
  agent.writer().write(make_leased_assign_frame(small, lease("lease-small")));
  expect(next_reply(agent.reader()).type == MessageType::result, "a task that fits runs");
  expect(agent.core().ledger().committed_bytes() == 0, "finished lease released");
}

void test_declared_slots_are_shared_with_the_local_build() {
  // This Mac's own build runs one toy task: a coordinator that declared one
  // toy slot finds it taken, one that declared two gets the second.
  AgentHarness agent([] {
    return TaskTypeCounts{{std::string(svp::exec::test::kToyTaskType), 1}};
  });
  const CoordinatorRuntime runtime = toy_runtime();
  WorkerSessionClient client = agent.client();
  CoordinatorHello hello = hello_for(runtime);
  hello.capacity = {{std::string(svp::exec::test::kToyTaskType), 1}};
  (void)client.hello(hello);
  TransferStats stats;
  client.ensure_runtime(runtime, stats);
  agent.writer().write(make_leased_assign_frame(toy_spec("task.toy.a_001", 8), lease("l1")));
  const Frame reply = next_reply(agent.reader());
  expect(reply.type == MessageType::reject &&
             lease_rejection_from_frame(reply).code == kRejectInsufficientSlots,
         "the only declared slot is in use here");
  expect(agent.core().slots().held(svp::exec::test::kToyTaskType) == 0, "nothing held");
}

void test_blob_get_returns_a_verified_blob() {
  AgentHarness agent;
  WorkerSessionClient client = agent.client();
  (void)client.hello(hello_for(toy_runtime()));
  const fs::path source = agent.scratch() / "package.bin";
  std::string content;
  for (int index = 0; index < 1000; ++index) {
    content += "package bytes " + std::to_string(index) + "\n";
  }
  write_file(source, content);
  const BlobRef blob = blob_ref_for(svp::exec::test::to_bytes(content));
  TransferStats stats;
  client.send_blobs({BlobSource{.ref = blob, .file = source}}, stats);
  const fs::path fetched = agent.scratch() / "fetched.bin";
  client.fetch_blob(blob, fetched);
  expect(read_file(fetched) == content, "the fetched blob is the stored blob");
  BlobRef absent = blob_ref_for(svp::exec::test::to_bytes("never stored"));
  expect_worker_error(
      WorkerErrorCode::configuration, [&] { client.fetch_blob(absent, fetched); },
      "a blob the worker does not hold");
  expect(read_file(fetched) == content, "a failed fetch leaves the destination alone");
}

// A blob file the tests send: `lines` numbered lines of `label`.
BlobSource blob_file(const fs::path& directory, const std::string& label, int lines) {
  std::string content;
  for (int index = 0; index < lines; ++index) {
    content += label + " " + std::to_string(index) + "\n";
  }
  const fs::path file = directory / (label + ".bin");
  write_file(file, content);
  return BlobSource{.ref = blob_ref_for(svp::exec::test::to_bytes(content)), .file = file};
}

// What the releasing session itself declared is deleted when the session
// ends (its own pin lasts until then); what it did not release stays.
void test_release_deletes_the_blob_when_the_session_ends() {
  AgentHarness agent({}, "coordinator-a");
  WorkerSessionClient client = agent.client();
  (void)client.hello(hello_for(toy_runtime()));
  const BlobSource source = blob_file(agent.scratch(), "source", 500);
  const BlobSource kept = blob_file(agent.scratch(), "model", 400);
  TransferStats stats;
  client.send_blobs({source, kept}, stats);
  client.release_blobs({source.ref});
  // Frames are handled in order: once BLOB_GET is answered, the release ran.
  client.fetch_blob(kept.ref, agent.scratch() / "fetched.bin");
  CasStore cas = agent.core().cas();
  expect(cas.has(source.ref.blake3), "the session's own pin keeps the blob while it runs");
  client.shutdown();
  expect(agent.wait() == AgentSessionEnd::shutdown, "session ends on SHUTDOWN");
  expect(!cas.has(source.ref.blake3), "the released blob is deleted when the session ends");
  expect(cas.has(kept.ref.blake3), "a blob that was not released stays");
  expect(agent.core().released().pending() == 0, "nothing left to delete");
}

// Another coordinator that declared the same blob keeps it, also after its
// own session ended, until it releases the blob too.
void test_release_keeps_a_blob_another_coordinator_claims() {
  AgentHarness agent({}, "coordinator-a");
  const BlobSource source = blob_file(agent.scratch(), "shared-source", 500);
  TransferStats stats;
  {
    CoreSession other(agent.core(), "coordinator-b");
    WorkerSessionClient client = other.client();
    (void)client.hello(hello_for(toy_runtime()));
    client.send_blobs({source}, stats);
    client.shutdown();
    expect(other.wait() == AgentSessionEnd::shutdown, "coordinator B's session ended");
  }
  WorkerSessionClient client = agent.client();
  (void)client.hello(hello_for(toy_runtime()));
  client.send_blobs({source}, stats);
  client.release_blobs({source.ref});
  client.shutdown();
  expect(agent.wait() == AgentSessionEnd::shutdown, "coordinator A's session ended");
  CasStore cas = agent.core().cas();
  expect(cas.has(source.ref.blake3), "coordinator B still claims the blob");
  {
    CoreSession other(agent.core(), "coordinator-b");
    WorkerSessionClient release = other.client();
    (void)release.hello(hello_for(toy_runtime()));
    release.release_blobs({source.ref});
    release.shutdown();
    expect(other.wait() == AgentSessionEnd::shutdown, "coordinator B's release session ended");
  }
  expect(!cas.has(source.ref.blake3), "deleted once every coordinator released it");
}

// ReleasedBlobs on its own: a claim made after a release keeps the blob
// until that coordinator releases it too, and a released blob that is gone
// already is forgotten.
void test_released_blobs_honour_later_claims() {
  TemporaryDirectory scratch("svp-released-blobs");
  CasStore cas = CasStore::at(scratch.path / "cache").value();
  const Blake3Digest blob = cas.put(svp::exec::test::to_bytes("released source")).value();
  const Blake3Digest absent = blob_ref_for(svp::exec::test::to_bytes("never stored")).blake3;
  ReleasedBlobs released;
  released.claim("coordinator-a", blob);
  released.release("coordinator-a", {blob, absent});
  released.claim("coordinator-b", blob);
  ReleaseSweep sweep = released.sweep(cas);
  expect(sweep.removed_blobs == 0 && cas.has(blob), "a later claim keeps the blob");
  expect(released.pending() == 0, "the claimed blob and the absent one are not pending");
  released.release("coordinator-b", {blob});
  sweep = released.sweep(cas);
  expect(sweep.removed_blobs == 1 && !cas.has(blob), "deleted once the last claim is released");
  expect(released.pending() == 0, "nothing left to delete");
}

// A blob released again while a sweep is removing it (another session found
// it gone, sent it again, and released it) stays released: the sweep that
// removed the earlier copy does not forget the newer release, and the next
// sweep deletes the resent blob.
void test_release_during_a_sweep_is_kept() {
  const Blake3Digest blob = blob_ref_for(svp::exec::test::to_bytes("resent source")).blake3;
  ReleasedBlobs released;
  released.claim("coordinator-a", blob);
  released.release("coordinator-a", {blob});
  ReleaseSweep sweep = released.sweep([&](const Blake3Digest& digest) -> CacheResult<BlobRemoval> {
    // Runs outside the sweep's lock: coordinator B resends and releases.
    released.claim("coordinator-b", digest);
    released.release("coordinator-b", {digest});
    return BlobRemoval::removed;
  });
  expect(sweep.removed_blobs == 1, "the earlier copy was removed");
  expect(released.pending() == 1, "the release made during the sweep is kept");
  std::vector<Blake3Digest> removed;
  sweep = released.sweep([&](const Blake3Digest& digest) -> CacheResult<BlobRemoval> {
    removed.push_back(digest);
    return BlobRemoval::removed;
  });
  expect(sweep.removed_blobs == 1 && removed == std::vector<Blake3Digest>{blob},
         "the next sweep deletes the resent blob");
  expect(released.pending() == 0, "nothing left to delete");
}

// Blobs no release reaches leave, least recently used first, once a session's
// end finds the cache over its size budget.
void test_cache_budget_is_enforced_when_a_session_ends() {
  TemporaryDirectory sources("svp-cache-budget");
  const BlobSource older = blob_file(sources.path, "older", 500);
  const BlobSource newer = blob_file(sources.path, "newer", 400);
  AgentHarness agent({}, "coordinator-a", CachePolicy{.max_bytes = newer.ref.bytes});
  WorkerSessionClient client = agent.client();
  (void)client.hello(hello_for(toy_runtime()));
  TransferStats stats;
  client.send_blobs({older}, stats);
  client.send_blobs({newer}, stats);
  CasStore cas = agent.core().cas();
  expect(cas.has(older.ref.blake3) && cas.has(newer.ref.blake3),
         "the session's pins keep both while it runs, over budget");
  client.shutdown();
  expect(agent.wait() == AgentSessionEnd::shutdown, "session ends on SHUTDOWN");
  expect(!cas.has(older.ref.blake3), "the least recently used blob is evicted");
  expect(cas.has(newer.ref.blake3), "the cache keeps what fits its budget");
}

// A blob a session declares again (BLOB_HAVE answers it present) counts as
// just used, so the budget evicts the one nobody asked for since.
void test_declared_blob_counts_as_recently_used() {
  TemporaryDirectory sources("svp-cache-recency");
  const BlobSource reused = blob_file(sources.path, "reused", 400);
  const BlobSource unused = blob_file(sources.path, "unused", 400);
  AgentHarness agent({}, "coordinator-a", CachePolicy{.max_bytes = reused.ref.bytes});
  WorkerSessionClient client = agent.client();
  (void)client.hello(hello_for(toy_runtime()));
  TransferStats stats;
  client.send_blobs({reused}, stats);
  client.send_blobs({unused}, stats);
  client.send_blobs({reused}, stats);  // already present: only declared
  client.shutdown();
  expect(agent.wait() == AgentSessionEnd::shutdown, "session ends on SHUTDOWN");
  CasStore cas = agent.core().cas();
  expect(cas.has(reused.ref.blake3), "the blob declared again stays");
  expect(!cas.has(unused.ref.blake3), "the blob nobody asked for since is evicted");
}

void test_tampered_runtime_is_never_run() {
  AgentHarness agent;
  const CoordinatorRuntime runtime = toy_runtime();
  WorkerSessionClient client = agent.client();
  (void)client.hello(hello_for(runtime));
  TransferStats stats;
  client.ensure_runtime(runtime, stats);
  const fs::path program = agent.core().runtimes().directory_of(runtime.runtime_id) / "bin/svp-builder";
  fs::permissions(program, fs::perms::owner_write, fs::perm_options::add);
  {
    std::ofstream append(program, std::ios::binary | std::ios::app);
    append << "tampered";
  }
  agent.writer().write(make_leased_assign_frame(toy_spec("task.toy.a_003", 10), lease("l")));
  const Frame reply = next_reply(agent.reader());
  expect(reply.type == MessageType::error, "ERROR instead of running");
  expect(reply.body.at("code") == "verification", "verification error: " + reply.body.dump());
  expect(agent.wait() == AgentSessionEnd::protocol_error, "session ends");
}

void test_bad_blob_is_refused() {
  AgentHarness agent;
  WorkerSessionClient client = agent.client();
  (void)client.hello(hello_for(toy_runtime()));
  const std::vector<std::byte> bytes = svp::exec::test::to_bytes("real content");
  BlobRef claimed = blob_ref_for(svp::exec::test::to_bytes("other content"));
  claimed.bytes = bytes.size();
  agent.writer().write(make_blob_chunk_frame(BlobChunk{.blob = claimed, .offset = 0}, bytes));
  agent.writer().write(make_blob_query_frame(BlobQuery{.blobs = {claimed}}));
  const Frame reply = next_reply(agent.reader());
  expect(reply.type == MessageType::error && reply.body.at("code") == "verification",
         "a blob that does not hash to its name is refused: " + reply.body.dump());
  expect(!agent.core().cas().has(claimed.blake3), "nothing stored");
  expect(agent.wait() == AgentSessionEnd::protocol_error, "session ends");
  expect(entries(agent.core().layout().sessions()) == 0, "partial blob removed");
}

void test_model_bundle_push_is_lock_verified() {
  AgentHarness agent;
  const fs::path cache = agent.scratch() / "coordinator-models";
  const nlohmann::json a = write_model_bundle(cache, "model_worker_test_a", "weights a\n");
  const nlohmann::json b = write_model_bundle(cache, "model_worker_test_b", "weights b\n");
  write_model_lock(cache, {a, b});
  const std::vector<ModelBundleSource> bundles = prepare_model_bundles(cache, {"model_worker_test_a"});
  expect(bundles.size() == 1, "one bundle selected");

  WorkerSessionClient client = agent.client();
  CoordinatorHello hello = hello_for(toy_runtime());
  hello.model_set = model_set_summary(cache);
  expect(hello.model_set && hello.model_set->model_set_id == "worker-test-set", "model set summary");
  (void)client.hello(hello);
  TransferStats stats;
  client.ensure_model_bundles(bundles, stats);
  expect(stats.model_bundles_pushed.size() == 1, "bundle pushed");
  expect(agent.core().models().has(bundles.front().bundle_blake3), "bundle installed");
  agent.core().models().verify(bundles.front().bundle_blake3);
  TransferStats again;
  client.ensure_model_bundles(bundles, again);
  expect(again.model_bundles_pushed.empty() && again.bytes_sent == 0, "not resent");

  // A manifest that does not match the lock entry fails the worker's lock
  // verification.
  ModelBundleSource forged = prepare_model_bundles(cache, {"model_worker_test_b"}).front();
  forged.manifest = bundles.front().manifest;
  try {
    client.ensure_model_bundles({forged}, again);
    throw std::runtime_error("a forged bundle was installed");
  } catch (const WorkerError& error) {
    expect(std::string(error.what()).find("verification") != std::string::npos,
           std::string("lock verification failed it: ") + error.what());
  }
  expect(!agent.core().models().has(forged.bundle_blake3), "forged bundle not installed");
}

// Tasks keep the utility cap launchd's Standard once gave the whole job; only
// the agent runs uncapped (session_process.hpp, launchd_job.hpp).
void test_session_process_runs_capped() {
  TemporaryDirectory runtime("svp-capped-session");
  // A session program that records its own scheduling priority.
  write_file(runtime.path / std::string(kSessionProgram),
             "#!/bin/sh\n/bin/ps -o pri= -p $$ > \"" + (runtime.path / "pri").string() + "\"\n");
  fs::permissions(runtime.path / std::string(kSessionProgram), fs::perms::owner_all);
  SessionProcess process = spawn_session_process(make_session_launch(
      runtime.path, runtime.path / "cas", runtime.path, runtime.path / "models", "ws-capped",
      Blake3Digest{}));
  (void)finish_session_process(process, std::chrono::seconds(10));
  const int priority = std::stoi(read_file(runtime.path / "pri"));
  // Utility threads run at priority 20; uncapped ones at 31 (more when the
  // caller is itself interactive).
  expect(priority <= 20, "the session process runs at utility priority or lower, not " +
                             std::to_string(priority));
}

// This process's assertions of `type` whose name starts with `prefix`, as
// the system lists them (`pmset -g assertions`).
std::vector<std::string> assertions(CFStringRef type, std::string_view prefix) {
  std::vector<std::string> names;
  CFDictionaryRef by_process = nullptr;
  if (IOPMCopyAssertionsByProcess(&by_process) != kIOReturnSuccess || by_process == nullptr) {
    return names;
  }
  const int pid = ::getpid();
  CFNumberRef key = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &pid);
  const auto list = static_cast<CFArrayRef>(CFDictionaryGetValue(by_process, key));
  CFRelease(key);
  for (CFIndex index = 0; list != nullptr && index < CFArrayGetCount(list); ++index) {
    const auto assertion = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(list, index));
    const auto listed_type =
        static_cast<CFStringRef>(CFDictionaryGetValue(assertion, kIOPMAssertionTypeKey));
    const auto name =
        static_cast<CFStringRef>(CFDictionaryGetValue(assertion, kIOPMAssertionNameKey));
    char text[256] = {};
    if (listed_type == nullptr || name == nullptr ||
        CFStringCompare(listed_type, type, 0) != kCFCompareEqualTo ||
        !CFStringGetCString(name, text, sizeof(text), kCFStringEncodingUTF8)) {
      continue;
    }
    if (std::string_view(text).starts_with(prefix)) {
      names.emplace_back(text);
    }
  }
  CFRelease(by_process);
  return names;
}

// Both of a session's assertions (stay_awake.hpp) named `prefix`.
std::size_t stay_awake_assertions(std::string_view prefix) {
  const std::vector<std::string> idle =
      assertions(kIOPMAssertionTypePreventUserIdleSystemSleep, prefix);
  const std::vector<std::string> system = assertions(kIOPMAssertionTypePreventSystemSleep, prefix);
  return idle.size() == system.size() ? idle.size() : 0;
}

// A worker whose energy settings sleep it, or that was woken to serve, stays
// awake while it serves a session, and sleeps as they say once it ends.
void test_a_session_keeps_the_mac_awake() {
  {
    const StayAwake direct("SVP test assertion");
    expect(direct.held(), "the system accepts both assertions");
    expect(stay_awake_assertions("SVP test assertion") == 1, "and lists one of each type");
  }
  expect(assertions(kIOPMAssertionTypePreventUserIdleSystemSleep, "SVP test assertion").empty() &&
             assertions(kIOPMAssertionTypePreventSystemSleep, "SVP test assertion").empty(),
         "released with their owner");
  expect(stay_awake_assertions(kSessionSleepAssertionPrefix) == 0, "no session, none held");
  {
    AgentHarness agent;
    WorkerSessionClient client = agent.client();
    (void)client.hello(hello_for(toy_runtime()));
    const std::vector<std::string> held =
        assertions(kIOPMAssertionTypePreventSystemSleep, kSessionSleepAssertionPrefix);
    expect(stay_awake_assertions(kSessionSleepAssertionPrefix) == 1 && held.size() == 1 &&
               held.front().find("ws-test-") != std::string::npos,
           "while the session runs, one of each type names it");
    client.shutdown();
    expect(agent.wait() == AgentSessionEnd::shutdown, "session ends on SHUTDOWN");
    const bool idle_released =
        assertions(kIOPMAssertionTypePreventUserIdleSystemSleep, kSessionSleepAssertionPrefix)
            .empty();
    const bool system_released =
        assertions(kIOPMAssertionTypePreventSystemSleep, kSessionSleepAssertionPrefix).empty();
    expect(idle_released && system_released, "released when the session ends");
  }
}

// After a session ends the Mac stays awake for the linger, so the next
// session of the same job does not find it asleep, and not longer.
void test_the_mac_stays_awake_briefly_after_a_session() {
  const auto linger = std::chrono::milliseconds{1'500};
  {
    AgentHarness agent({}, {}, {}, linger);
    WorkerSessionClient client = agent.client();
    (void)client.hello(hello_for(toy_runtime()));
    client.shutdown();
    expect(agent.wait() == AgentSessionEnd::shutdown, "session ends on SHUTDOWN");
    const std::vector<std::string> lingering =
        assertions(kIOPMAssertionTypePreventSystemSleep, kSessionSleepAssertionPrefix);
    expect(stay_awake_assertions(kSessionSleepAssertionPrefix) == 1 && lingering.size() == 1 &&
               lingering.front().ends_with("(ended)"),
           "after the session, one of each type holds the Mac for the linger");
  }
  std::this_thread::sleep_for(linger + std::chrono::milliseconds{1'000});
  expect(assertions(kIOPMAssertionTypePreventSystemSleep, kSessionSleepAssertionPrefix).empty() &&
             assertions(kIOPMAssertionTypePreventUserIdleSystemSleep, kSessionSleepAssertionPrefix)
                 .empty(),
         "released once the linger has passed");
}

void test_disconnect_stops_the_session_process() {
  AgentHarness agent;
  const CoordinatorRuntime runtime = toy_runtime();
  WorkerSessionClient client = agent.client();
  (void)client.hello(hello_for(runtime));
  TransferStats stats;
  client.ensure_runtime(runtime, stats);
  agent.writer().write(make_leased_assign_frame(toy_spec("task.toy.a_004", 11), lease("l4")));
  expect(next_reply(agent.reader()).type == MessageType::result, "session process running");
  expect(agent.finish() == AgentSessionEnd::input_closed, "disconnect ends the session");
  expect(entries(agent.core().layout().sessions()) == 0, "scratch removed on disconnect");
  expect(agent.core().active_sessions.load() == 0, "no active sessions");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: svp-exec-worker-agent-session-tests <svp-exec-test-worker>\n";
    return 2;
  }
  g_test_worker = fs::absolute(argv[1]);
  std::signal(SIGPIPE, SIG_IGN);
  return run_tests(
      "svp-exec-worker-agent-session-tests",
      {
          {"OS mismatch refuses the session", test_os_mismatch_refuses_the_session},
          {"member key is issued over a proven session",
           test_member_key_is_issued_over_a_proven_session},
          {"pushed runtime runs a toy task", test_pushed_runtime_runs_a_toy_task},
          {"admission rejects a task that does not fit",
           test_admission_rejects_a_task_that_does_not_fit},
          {"declared slots are shared with the local build",
           test_declared_slots_are_shared_with_the_local_build},
          {"BLOB_GET returns a verified blob", test_blob_get_returns_a_verified_blob},
          {"release deletes the blob when the session ends",
           test_release_deletes_the_blob_when_the_session_ends},
          {"release keeps a blob another coordinator claims",
           test_release_keeps_a_blob_another_coordinator_claims},
          {"released blobs honour later claims", test_released_blobs_honour_later_claims},
          {"release during a sweep is kept", test_release_during_a_sweep_is_kept},
          {"cache budget is enforced when a session ends",
           test_cache_budget_is_enforced_when_a_session_ends},
          {"declared blob counts as recently used", test_declared_blob_counts_as_recently_used},
          {"tampered runtime is never run", test_tampered_runtime_is_never_run},
          {"bad blob is refused", test_bad_blob_is_refused},
          {"model bundle push is lock-verified", test_model_bundle_push_is_lock_verified},
          {"disconnect stops the session process", test_disconnect_stops_the_session_process},
          {"a session keeps the Mac awake", test_a_session_keeps_the_mac_awake},
          {"the Mac stays awake briefly after a session",
           test_the_mac_stays_awake_briefly_after_a_session},
          {"session process runs capped", test_session_process_runs_capped},
      });
}
