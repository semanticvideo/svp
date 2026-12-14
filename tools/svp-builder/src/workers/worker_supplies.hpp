#pragma once

// What a coordinator brings every worker session before tasks flow (plan
// §4.1, §4.3): HELLO with this build's runtime, macOS, and thread plan (the
// worker refuses mismatches), then the runtime, the model bundles the tasks
// load, and the blobs they read (a build's source, a calibration clip), each
// sent only when the worker lacks it and verified there by BLAKE3.

#include "source_relay.hpp"

#include "svp/exec/frame_stream.hpp"
#include "svp/exec/remote/remote_executor.hpp"
#include "svp/exec/worker/blob_source.hpp"
#include "svp/exec/worker/coordinator_session.hpp"
#include "svp/exec/worker/hello_messages.hpp"
#include "svp/exec/worker/model_bundles.hpp"
#include "svp/exec/worker/runtime_source.hpp"

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace svp::builder::workers {

struct WorkerSupplies {
  svp::exec::worker::CoordinatorHello hello;
  svp::exec::worker::CoordinatorRuntime runtime;
  std::vector<svp::exec::worker::ModelBundleSource> models;
  std::vector<svp::exec::worker::BlobSource> blobs;
  // Calibration sessions do not declare capacity in HELLO. Identify their
  // speech clip transfers for diagnostics without changing admission.
  std::string asr_calibration_executor;
};

struct SuppliedSession {
  svp::exec::worker::WorkerHelloAck ack;
  svp::exec::worker::TransferStats stats;
  // What the source relay said about this worker (source_relay.hpp
  // RelayPart::note); empty without one.
  std::string relay_note;
};

// On an open session: HELLO, then the runtime, models, and blobs. With a
// `seat` in a build's source relay (source_relay.hpp), the worker takes its
// part before the blobs, and only what the relay did not deliver is sent.
// models_ready can launch independent calibration before relay setup.
// A worker that takes no frame or sends no answer within kSupplyStallLimit
// (stall_limits.hpp) is cut off (`cut` cancels the session's stream).
// Throws WorkerError (refused, protocol, verification, io).
SuppliedSession supply_worker_session(svp::exec::FrameReader& reader,
                                      svp::exec::FrameWriter& writer,
                                      const WorkerSupplies& supplies,
                                      const std::function<void()>& cut,
                                      SourceRelaySeat* seat = nullptr,
                                      const std::function<void(const svp::exec::worker::WorkerHelloAck&)>&
                                          models_ready = {});

// `supplies` whose HELLO declares `slots` of `task_type` (M6 slot sharing,
// slot_sharing.hpp): what a session restricted to that type tells the worker
// it measured, so a worker serving several coordinators shares that type's
// slots among them.
[[nodiscard]] std::shared_ptr<const WorkerSupplies> declaring_capacity(
    const std::shared_ptr<const WorkerSupplies>& supplies, std::string_view task_type,
    std::size_t slots);

// `options` whose sessions (and every reconnect) are checked and supplied
// before their leases are sent (supply_worker_session as the session
// preamble), and which wait for the worker to restart when a previous
// session's HELLO_ACK showed its service will switch to another runtime once
// that session ended (before_connect, worker_restart.hpp; the watch is shared
// by every executor of this process to that worker). `on_supplied`, when
// set, hears what each session's supply sent.
[[nodiscard]] svp::exec::remote::RemoteExecutorOptions with_supplied_sessions(
    svp::exec::remote::RemoteExecutorOptions options,
    std::shared_ptr<const WorkerSupplies> supplies,
    std::function<void(const svp::exec::worker::TransferStats&)> on_supplied = {});

}  // namespace svp::builder::workers
