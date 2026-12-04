#pragma once

// The worker agent's side of one coordinator session (plan §3.1, §4.3,
// §4.4). Transport-independent: it runs over any FrameReader / FrameWriter
// pair, so the same code serves an authenticated TLS connection in the
// launchd job and a socket pair in tests.
//
//   1. HELLO -> HELLO_ACK. The session is refused (and ends) when the
//      protocol major, CPU architecture, or macOS product version differs
//      from this worker's, or the coordinator's thread plan is not
//      host-independent (hello_messages.hpp evaluate_hello).
//   2. RUNTIME_HAVE / RUNTIME_PUT and BLOB_HAVE / BLOB_PUT: blobs into the
//      worker CAS, runtimes and model bundles assembled from them and
//      verified before they are installed (runtime_store.hpp,
//      model_bundles.hpp).
//   3. The first ASSIGN starts the session process (session_process.hpp)
//      from HELLO's runtime_id, after verifying every file of that runtime
//      against its manifest. ASSIGN passes memory admission (admission.hpp,
//      which reads each session process's memory through session_memory.hpp)
//      or is answered with REJECT; CANCEL and SHUTDOWN are forwarded; the
//      session process's HEARTBEAT / RESULT / ERROR frames are relayed back.
//   4. On SHUTDOWN, end of input, or a protocol error, the session process
//      gets the grace period to exit and is then killed, and the session's
//      scratch directory (and any partial blob) is deleted.
//   5. Every blob a BLOB_HAVE query names is pinned in the worker CAS for
//      the session's lifetime (holder `<session id>.agent`), so no other
//      coordinator's release deletes what this session still declares.
//      BLOB_RELEASE (protocol 1.2) hands blobs to the agent's ReleasedBlobs
//      (released_blobs.hpp), which deletes them once nothing pins them; the
//      agent tries again when each session ends, after its session process
//      has exited and its pins are gone. Then it evicts least-recently-used
//      unpinned blobs down to the cache's size budget, so blobs no release
//      reaches (a coordinator that crashed or lost the connection first, or
//      a release the agent forgot by restarting) do not stay forever.
//   6. The source relay (protocol 1.3, relay_messages.hpp), on a session
//      whose pairing is proven: RELAY_ACCEPT holds a ticket for this
//      session (source_relays.hpp) and pins its blobs as BLOB_HAVE does;
//      RELAY_FORWARD opens the forward to the next worker, which this
//      session's own BLOB_PUT chunks feed, or, after RELAY_ACCEPT, the
//      relay connection's; RELAY_WAIT reports until the ticket ends. The
//      ticket and the forward end with the session.
//   7. While the session handles a BLOB_PUT that completes a blob, a model
//      bundle's BLOB_PUT, or a RUNTIME_PUT, it reports
//      WORKING (protocol 1.4, work_reports.hpp) to a coordinator whose HELLO
//      speaks 1.4, so that coordinator times the work (stall_limits.hpp).
//
// A put or query the worker cannot honour is answered with ERROR
// {"code","message"} and ends the session, as plan §4.3 defines ERROR.

#include "svp/exec/cas_store.hpp"
#include "svp/exec/frame_limits.hpp"
#include "svp/exec/frame_stream.hpp"
#include "svp/exec/loopback_executor.hpp"
#include "svp/exec/worker/admission.hpp"
#include "svp/exec/worker/hello_messages.hpp"
#include "svp/exec/worker/host_facts.hpp"
#include "svp/exec/worker/model_bundles.hpp"
#include "svp/exec/worker/released_blobs.hpp"
#include "svp/exec/worker/runtime_store.hpp"
#include "svp/exec/worker/session_memory.hpp"
#include "svp/exec/worker/session_process.hpp"
#include "svp/exec/worker/slot_sharing.hpp"
#include "svp/exec/worker/source_relays.hpp"
#include "svp/exec/worker/worker_layout.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace svp::exec::worker {

// AgentCore::enforce_cache_budget: a session process holds the eviction lock
// only while it adds a pin; five tries 50 ms apart hold a session's end at
// most a quarter second.
inline constexpr int kEvictionAttempts = 5;
// How long the Mac stays awake after a session ends (AgentCore::linger_awake).
// The sessions of one job follow each other about a second apart (a
// worker's calibration is eight), and a worker that its coordinator woke
// fell asleep again 1-2 s after each one ended, to be woken by the next; a
// minute covers the gaps and an idle worker still sleeps a minute later.
inline constexpr std::chrono::milliseconds kDefaultSessionLinger{60'000};
inline constexpr std::chrono::milliseconds kEvictionRetryPause{50};

struct AgentCoreOptions {
  WorkerLayout layout;
  HostFacts host;
  AdmissionPolicy admission{};
  // The runtime the agent itself runs from, when known (reported only).
  std::optional<Blake3Digest> agent_runtime_id;
  std::chrono::milliseconds shutdown_grace = kDefaultWorkerShutdownGrace;
  FrameLimits frame_limits{};
  // The worker cache's size budget (cache_policy.hpp), enforced when each
  // session ends.
  CachePolicy cache_policy{};
  // How long the Mac stays awake after each session ends; zero: not at all.
  std::chrono::milliseconds session_linger = kDefaultSessionLinger;
  // Injectable for tests; default sample_memory().
  std::function<MemorySnapshot()> sample_memory;
  // Injectable for tests: a session process's memory in use
  // (session_memory.hpp); default process_resident_bytes().
  SessionMemory::Probe sample_process_memory;
  // Injectable for tests; default spawn_session_process().
  SessionLauncher launcher;
  // This Mac's own build's running tasks per type (local_load.hpp); empty
  // when nothing local is counted (tests). run_worker_agent reads the
  // LocalLoad directory.
  SlotSharing::LocalLoad local_load;
  std::chrono::milliseconds slot_contention_window = kDefaultSlotContentionWindow;
  // Called after a session installed a runtime (RUNTIME_PUT), so the service
  // can consider moving to it (service_updater.hpp). Empty: nothing.
  std::function<void()> runtime_installed;
  // The service's self-update state for HELLO_ACK (hello_messages.hpp
  // `service`). Empty: not reported.
  std::function<ServiceUpdateState()> service_state;
  // This worker's id, reported in HELLO_ACK (worker_identity.hpp); empty:
  // not reported.
  std::string worker_id;
  // The worker's fleet state for HELLO_ACK `fleet`; empty or nullopt: not
  // reported (and FLEET_MEMBER refused).
  std::function<std::optional<FleetJoinState>()> fleet_state;
  // Stores a member key a proven coordinator issued (fleet_member_messages.hpp);
  // returns "" when stored, else why not.
  std::function<std::string(const std::string& join_id, const std::vector<std::byte>& key)>
      store_member_key;
  // How this worker takes part in a source relay (source_relays.hpp); with
  // no accept_keys, it takes no ticket but still forwards.
  SourceRelaysOptions relay{};
};

// State shared by every session of one agent. Thread-safe.
class AgentCore {
 public:
  // Creates the worker layout and opens its CAS. Throws WorkerError(io).
  explicit AgentCore(AgentCoreOptions options);

  [[nodiscard]] const AgentCoreOptions& options() const noexcept { return options_; }
  [[nodiscard]] const WorkerLayout& layout() const noexcept { return options_.layout; }
  [[nodiscard]] AdmissionLedger& ledger() noexcept { return ledger_; }
  [[nodiscard]] SlotSharing& slots() noexcept { return slots_; }
  [[nodiscard]] SessionMemory& session_memory() noexcept { return session_memory_; }
  [[nodiscard]] ReleasedBlobs& released() noexcept { return released_; }
  [[nodiscard]] SourceRelays& relays() noexcept { return relays_; }
  [[nodiscard]] const WorkerRuntimeStore& runtimes() const noexcept { return runtimes_; }
  [[nodiscard]] const WorkerModelStore& models() const noexcept { return models_; }
  [[nodiscard]] CasStore cas() const { return cas_; }
  // Evicts down to the cache's size budget, one session's end at a time, so
  // a second never finds the first holding the eviction lock. Still `busy`
  // (a session process adding pins), it tries again kEvictionAttempts times
  // before leaving the rest to the next session's end.
  void enforce_cache_budget();
  // Keeps the Mac awake for options().session_linger more, after the session
  // `session_id` ended (stay_awake.hpp), so the next session of the same job
  // does not find it asleep.
  void linger_awake(const std::string& session_id) const;
  [[nodiscard]] MemorySnapshot memory() const;
  [[nodiscard]] SessionProcess launch(const SessionLaunch& launch) const;

  // HELLO_ACK describing this worker now.
  [[nodiscard]] WorkerHelloAck describe(const Blake3Digest& requested_runtime,
                                        std::optional<SessionRefusal> refusal) const;

  std::atomic<std::uint64_t> active_sessions{0};

 private:
  AgentCoreOptions options_;
  AdmissionLedger ledger_;
  SlotSharing slots_;
  SessionMemory session_memory_;
  ReleasedBlobs released_;
  SourceRelays relays_;
  WorkerRuntimeStore runtimes_;
  WorkerModelStore models_;
  CasStore cas_;
  std::mutex eviction_mutex_;
};

enum class AgentSessionEnd {
  refused,
  input_closed,
  shutdown,
  protocol_error,
  // The session process exited or sent bytes the agent could not relay.
  session_process_lost,
};

[[nodiscard]] std::string_view agent_session_end_name(AgentSessionEnd end) noexcept;

// The name of a session's stay-awake assertions, before its session id.
inline constexpr std::string_view kSessionSleepAssertionPrefix = "SVP worker session ";

// Serves one session until it ends, keeping the Mac awake until then
// (stay_awake.hpp). `worker_session_id` must be a record
// identifier unique on this worker (it names the scratch directory and is
// stamped into results). `close_input` must make a blocked input.read()
// return (the transport's cancel); it is called when the session process
// is lost so the coordinator sees the session end. `coordinator_id` names
// who the session serves (the pairing it came in on) for slot sharing; empty
// counts the session as a coordinator of its own.
AgentSessionEnd serve_agent_session(AgentCore& core, FrameReader& input, FrameWriter& output,
                                    const std::string& worker_session_id,
                                    const std::function<void()>& close_input,
                                    std::string_view coordinator_id = {});

// Which coordinator a session serves, decided from its HELLO: the pairing id
// whose proof verified (pairing_proof.hpp), or "" for a coordinator that
// sent none, where the resolver serves one (it counts as a coordinator of
// its own; the worker's listener refuses it, pairings_server.hpp). Throws
// WorkerError(refused) for a session it does not serve; the session then
// ends with ERROR before HELLO_ACK.
using CoordinatorResolver = std::function<std::string(const CoordinatorHello& hello)>;

// As above, with the coordinator decided by `resolve` after HELLO.
AgentSessionEnd serve_agent_session(AgentCore& core, FrameReader& input, FrameWriter& output,
                                    const std::string& worker_session_id,
                                    const std::function<void()>& close_input,
                                    const CoordinatorResolver& resolve);

}  // namespace svp::exec::worker
