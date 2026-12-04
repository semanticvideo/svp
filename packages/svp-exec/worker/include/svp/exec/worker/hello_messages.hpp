#pragma once

// HELLO / HELLO_ACK (plan §4.1, §4.3): the first exchange of every worker
// session, before any runtime, blob, or lease moves.
//
// HELLO (coordinator -> worker), no payloads:
//   {"host":{HostFacts},
//    "model_set":{"model_lock_blake3":"<hex>","model_set_id":"..."},  optional
//    "protocol":{"major":M,"minor":m},
//    "runtime_id":"b3:<hex>",
//    "runtime_kind":"bundle"|"builder_only",
//    "thread_plan":{"host_independent":bool,"plan":{ThreadPlan JSON}},
//    "capacity":{"<task_type>":slots, ...},                        optional
//    "pairing":{"id":"<pairing id>","proof":"<64 hex>"}}           optional
//
// `pairing` (pairing_proof.hpp) proves which pairing secret the coordinator
// holds, bound to this TLS connection: one worker listener serves every
// pairing, and the TLS stack does not tell the worker which PSK a peer used.
// A worker's listener refuses a HELLO without it (pairings_server.hpp), so a
// coordinator that predates it must be updated first. An AgentCore served
// without a resolver treats such a session as a coordinator of its own
// (slot_sharing.hpp, released_blobs.hpp).
//
// HELLO_ACK (worker -> coordinator), no payloads:
//   {"accepted":bool,
//    "agent_runtime_id":"b3:<hex>",                 optional
//    "cache":{"blob_count":n,"total_bytes":n},
//    "disk":{"available_bytes":n},
//    "host":{HostFacts},
//    "memory":{"available_bytes":n,"pressure":"normal"|"warning"|"critical",
//              "reserve_bytes":n},
//    "model_bundles":["<bundle_blake3 hex>", ...],
//    "protocol":{"major":M,"minor":m},
//    "refusal":{"code":"...","message":"..."},      only when accepted=false
//    "runtime_present":bool,
//    "runtimes":["b3:<hex>", ...],
//    "service":{"declined_runtimes":["b3:<hex>", ...],             optional
//               "pending":{"bytes":n,"release_stamp":n,
//                          "runtime_id":"b3:<hex>"},             optional
//               "release_stamp":n,                               optional
//               "self_update":bool},
//    "sessions":{"active":n},
//    "fleet":{"fleet_id","join_id","member":bool},                 optional
//    "worker_id":"svpn-<24 hex>"}                                   optional
//
// `fleet` (workers installed with `worker install --join`): the fleet the
// worker belongs to, its key-bound join id, and whether it holds its member
// key; a coordinator of that fleet issues a missing one over its proven
// pairing session (fleet_join.hpp FLEET_MEMBER).
//
// `worker_id` (worker_identity.hpp) is what the worker's own Bonjour
// instance advertises; coordinators store it with the pairing and find the
// worker by it from then on.
//
// `service` (sent by workers that move themselves to newer runtimes,
// service_updater.hpp; older workers omit it) lets a coordinator tell when a
// runtime it pushes will make the worker's service restart
// (worker_restart_wait.hpp): whether the service updates itself, the release
// stamp of the runtime it runs (runtime_release.hpp; absent when unstamped),
// the runtimes it already refused to switch to (failed test-start), and
// `pending`: the runtime it has committed to switch to once no session is
// live (or is switching to now), whoever installed it, with its release stamp
// and size, so every coordinator, not only the one that pushed it, waits for
// the restart before its next session.
//
// HostFacts JSON:
//   {"arch","cpu_brand","efficiency_cpus","logical_cpus",
//    "os":{"build","product_version"},"performance_cpus",
//    "physical_memory_bytes"}
//
// Unlike task and lease frames, unknown members are ignored here: these two
// messages are where peers of different minor protocol versions meet, and a
// newer minor may add members an older peer does not know (plan §4.1:
// "majors must match, minor may differ"). Everything carries what capacity
// calibration (a later step) needs: logical CPUs and their performance /
// efficiency split, physical and available memory, and the coordinator's
// thread plan.

#include "svp/exec/blake3_digest.hpp"
#include "svp/exec/frame.hpp"
#include "svp/exec/worker/host_facts.hpp"

#include <cstdint>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace svp::exec::worker {

struct ProtocolVersion {
  std::uint32_t major = 0;
  std::uint32_t minor = 0;

  bool operator==(const ProtocolVersion&) const = default;
};

// 1.0: HELLO / HELLO_ACK, RUNTIME_HAVE / RUNTIME_PUT, BLOB_HAVE / BLOB_PUT,
// REJECT, and the lease messages of svp-exec (lease_frames.hpp).
// 1.1: HELLO `capacity` (slot sharing across coordinators, slot_sharing.hpp)
// and BLOB_GET (a coordinator fetching a blob a task stored on the worker,
// transfer_messages.hpp). A 1.0 peer ignores the one and never sends the
// other.
// 1.2: BLOB_RELEASE (a coordinator releasing a finished build's source on
// the worker, transfer_messages.hpp). Sent only to a worker whose HELLO_ACK
// says it understands it (worker_accepts_blob_release); an older worker
// would end the session on an unknown message, and keeps its blobs until
// its cache budget evicts them.
// 1.3: the source relay (relay_messages.hpp): RELAY_ACCEPT, RELAY_FORWARD,
// and RELAY_WAIT, sent only to a worker whose HELLO_ACK says it understands
// them (worker_accepts_source_relay); an older worker is sent its copy
// directly, as before.
// 1.4: WORKING (transfer_messages.hpp), a worker reporting that it is still
// at its own work on a put, so the coordinator times that work like every
// other wait (stall_limits.hpp). Each side sends or expects it only when the
// other speaks 1.4 (speaks_work_reports); with an older peer that work stays
// untimed, as before.
inline constexpr ProtocolVersion kWorkerProtocolVersion{1, 4};

// The first minor of major 1 whose workers understand BLOB_RELEASE.
inline constexpr std::uint32_t kBlobReleaseMinorVersion = 2;

// The first minor of major 1 whose workers take part in a source relay.
inline constexpr std::uint32_t kSourceRelayMinorVersion = 3;

// The first minor of major 1 whose peers send and understand WORKING.
inline constexpr std::uint32_t kWorkReportsMinorVersion = 4;

[[nodiscard]] bool protocol_compatible(ProtocolVersion local, ProtocolVersion peer) noexcept;

// Whether a worker that answered HELLO with `worker` understands
// BLOB_RELEASE.
[[nodiscard]] bool worker_accepts_blob_release(ProtocolVersion worker) noexcept;

// Whether a worker that answered HELLO with `worker` takes part in a source
// relay (relay_messages.hpp).
[[nodiscard]] bool worker_accepts_source_relay(ProtocolVersion worker) noexcept;

// Whether a peer (a worker's HELLO_ACK, or a coordinator's HELLO) that
// speaks `peer` sends and understands WORKING.
[[nodiscard]] bool speaks_work_reports(ProtocolVersion peer) noexcept;

// How the coordinator's runtime was assembled (plan §3.2): a full bundle
// (svp-builder plus the pinned ffmpeg, ffprobe, and sherpa-onnx), or only
// svp-builder because no bundle is installed next to it. With builder_only,
// a worker's svp-builder resolves those tools the same way a local build
// without a bundle does (runtime_tools.hpp); the kind is recorded so reports
// show the fallback.
enum class RuntimeKind { bundle, builder_only };

[[nodiscard]] std::string_view runtime_kind_name(RuntimeKind kind) noexcept;
[[nodiscard]] std::optional<RuntimeKind> parse_runtime_kind(std::string_view name) noexcept;

struct ModelSetSummary {
  std::string model_set_id;
  // BLAKE3 of the coordinator's model-lock.json bytes.
  Blake3Digest model_lock_blake3{};

  bool operator==(const ModelSetSummary&) const = default;
};

// HELLO `pairing`: the pairing a coordinator speaks for, and its proof.
struct PairingProof {
  std::string pairing_id;
  // 64 lowercase hex: keyed BLAKE3 over this connection's TLS exporter.
  std::string proof;

  bool operator==(const PairingProof&) const = default;
};

struct CoordinatorHello {
  ProtocolVersion protocol = kWorkerProtocolVersion;
  Blake3Digest runtime_id{};
  RuntimeKind runtime_kind = RuntimeKind::bundle;
  HostFacts host;
  // svp::models::thread_plan_to_json of the coordinator's plan, and whether
  // it fixes every runtime's thread count (thread_plan_is_host_independent).
  nlohmann::json thread_plan = nlohmann::json::object();
  bool thread_plan_host_independent = false;
  std::optional<ModelSetSummary> model_set;
  // The slots this session's coordinator measured for this worker, per task
  // type it will send (its RemoteExecutor's `slots`). The worker shares each
  // type's slots among the coordinators using it (slot_sharing.hpp). Empty
  // for sessions that declare none (pairing, calibration, 1.0
  // coordinators): their leases are admitted by memory alone, as before.
  std::map<std::string, std::uint64_t, std::less<>> capacity;
  // Set by the coordinator's connection (pairing_proof.hpp), never by hand.
  std::optional<PairingProof> pairing;

  bool operator==(const CoordinatorHello&) const = default;
};

// Why a worker refuses a whole session (plan §4.1 mismatch behaviour).
enum class SessionRefusalCode {
  // Protocol majors differ.
  protocol_mismatch,
  // macOS product versions differ (plan §4.1 `os`: "worker refuses work and
  // reports it").
  os_mismatch,
  // CPU architectures differ (plan §0: Apple Silicon only).
  arch_mismatch,
  // The coordinator's thread plan leaves a count to the host, so output
  // could depend on which Mac ran a task (plan §3.5).
  thread_plan_host_dependent,
};

[[nodiscard]] std::string_view session_refusal_code_name(SessionRefusalCode code) noexcept;
[[nodiscard]] std::optional<SessionRefusalCode> parse_session_refusal_code(
    std::string_view name) noexcept;

struct SessionRefusal {
  SessionRefusalCode code = SessionRefusalCode::protocol_mismatch;
  std::string message;

  bool operator==(const SessionRefusal&) const = default;
};

// A runtime the worker's service has committed to switch to.
struct PendingServiceSwitch {
  Blake3Digest runtime_id{};
  std::uint64_t release_stamp = 0;
  // Total bytes of the runtime's files (sizes the coordinator's wait).
  std::uint64_t bytes = 0;

  bool operator==(const PendingServiceSwitch&) const = default;
};

// The worker service's self-update state, as HELLO_ACK reports it.
struct ServiceUpdateState {
  bool self_update = false;
  std::optional<std::uint64_t> release_stamp;
  std::vector<Blake3Digest> declined_runtimes;
  std::optional<PendingServiceSwitch> pending;

  bool operator==(const ServiceUpdateState&) const = default;
};

// HELLO_ACK `fleet`.
struct FleetJoinState {
  std::string fleet_id;
  std::string join_id;
  bool member = false;

  bool operator==(const FleetJoinState&) const = default;
};

struct WorkerHelloAck {
  ProtocolVersion protocol = kWorkerProtocolVersion;
  // Set exactly when the worker refused the session.
  std::optional<SessionRefusal> refusal;
  HostFacts host;
  MemorySnapshot memory;
  // Admission reserve this worker keeps free (admission.hpp).
  std::uint64_t memory_reserve_bytes = 0;
  std::uint64_t disk_available_bytes = 0;
  std::uint64_t cache_blob_count = 0;
  std::uint64_t cache_total_bytes = 0;
  // Whether HELLO's runtime_id is installed and its manifest decodes.
  bool runtime_present = false;
  std::vector<Blake3Digest> runtimes;
  // bundle_blake3 of every verified model bundle the worker holds.
  std::vector<Blake3Digest> model_bundles;
  std::uint64_t active_sessions = 0;
  // The runtime the worker agent itself runs from, when it knows it.
  std::optional<Blake3Digest> agent_runtime_id;
  // Absent from workers that predate self-update.
  std::optional<ServiceUpdateState> service;
  // Absent from workers that predate worker ids.
  std::string worker_id;
  // Absent from workers without a join credential (or predating it).
  std::optional<FleetJoinState> fleet;

  [[nodiscard]] bool accepted() const noexcept { return !refusal.has_value(); }
  bool operator==(const WorkerHelloAck&) const = default;
};

[[nodiscard]] nlohmann::json host_facts_to_json(const HostFacts& facts);
[[nodiscard]] HostFacts host_facts_from_json(const nlohmann::json& value, std::string_view path);

[[nodiscard]] nlohmann::json pairing_proof_to_json(const PairingProof& proof);

[[nodiscard]] Frame make_hello_frame(const CoordinatorHello& hello);
// Throws ExecError (frame_malformed, missing_field, wrong_type,
// invalid_value, invalid_digest) for a body that is not a HELLO.
[[nodiscard]] CoordinatorHello hello_from_frame(const Frame& frame);

[[nodiscard]] Frame make_hello_ack_frame(const WorkerHelloAck& ack);
[[nodiscard]] WorkerHelloAck hello_ack_from_frame(const Frame& frame);

// The worker's session decision: nullopt to accept, otherwise why not.
// Checks, in order: protocol major, CPU architecture, macOS product version,
// and that the thread plan parses, is host-independent, and agrees with the
// flag HELLO carries.
[[nodiscard]] std::optional<SessionRefusal> evaluate_hello(const CoordinatorHello& hello,
                                                           const HostFacts& worker);

}  // namespace svp::exec::worker
