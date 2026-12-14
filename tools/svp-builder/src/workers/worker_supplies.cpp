#include "supply_measure.hpp"
#include "worker_supplies.hpp"

#include "worker_restart.hpp"

#include <chrono>

#include "svp/exec/worker/pairing_proof.hpp"
#include "svp/exec/worker/stall_guard.hpp"
#include "svp/exec/worker/stall_limits.hpp"
#include "svp/exec/worker/worker_id_book.hpp"

namespace svp::builder::workers {

SuppliedSession supply_worker_session(svp::exec::FrameReader& reader,
                                      svp::exec::FrameWriter& writer,
                                      const WorkerSupplies& supplies,
                                      const std::function<void()>& cut, SourceRelaySeat* seat,
                                      const std::function<void(const svp::exec::worker::WorkerHelloAck&)>&
                                          models_ready) {
  svp::exec::worker::StallGuard stall(svp::exec::worker::kSupplyStallLimit, cut, "the worker");
  svp::exec::worker::WorkerSessionClient client(reader, writer);
  client.bound_by(&stall);
  SuppliedSession session;
  using Clock = std::chrono::steady_clock;
  const bool measure = svp::progress::measurement_enabled() &&
      (!supplies.asr_calibration_executor.empty() ||
       supplies.hello.capacity.contains("asr.chunk_batch"));
  const auto before_hello = measure ? Clock::now() : Clock::time_point{};
  session.ack = client.hello(supplies.hello);
  client.ensure_runtime(supplies.runtime, session.stats);
  client.ensure_model_bundles(supplies.models, session.stats);
  if (seat != nullptr) {
    supply_event("runtime_models", session.ack.worker_id);
    if (models_ready) models_ready(session.ack);
    const RelayPart part = seat->take_part(client, session.ack);
    session.stats.bytes_relayed = part.bytes_relayed;
    session.relay_note = part.note;
  }
  const auto before_blobs = measure ? Clock::now() : Clock::time_point{};
  const auto bytes_before_blobs = session.stats.bytes_sent;
  client.send_blobs(supplies.blobs, session.stats);
  if (measure) {
    const nlohmann::json timing{
        {"worker", session.ack.worker_id},
        {"calibration_executor", supplies.asr_calibration_executor},
        {"hello_runtime_models_s", std::chrono::duration<double>(before_blobs - before_hello).count()},
        {"bytes", session.stats.bytes_sent - bytes_before_blobs},
        {"blob_supply_s", std::chrono::duration<double>(
             Clock::now() - before_blobs).count()},
    };
    svp::progress::measurement_log("asr_blob_supply", timing.dump());
  }
  return session;
}

std::shared_ptr<const WorkerSupplies> declaring_capacity(
    const std::shared_ptr<const WorkerSupplies>& supplies, std::string_view task_type,
    std::size_t slots) {
  auto declaring = std::make_shared<WorkerSupplies>(*supplies);
  declaring->hello.capacity = {{std::string(task_type), slots}};
  return declaring;
}

svp::exec::remote::RemoteExecutorOptions with_supplied_sessions(
    svp::exec::remote::RemoteExecutorOptions options,
    std::shared_ptr<const WorkerSupplies> supplies,
    std::function<void(const svp::exec::worker::TransferStats&)> on_supplied) {
  const svp::exec::remote::PairingKey key = options.connector.pairing;
  const std::shared_ptr<svp::exec::worker::RuntimeSwitchWatch> watch =
      runtime_switch_watch(key.pairing_id, supplies->runtime);
  options.connector.worker_id =
      svp::exec::worker::default_worker_id_book().worker_id_of(key.pairing_id);
  svp::exec::worker::use_address_book(options.connector,
                                      svp::exec::worker::default_worker_id_book());
  options.session_preamble = [supplies, watch, key, on_supplied = std::move(on_supplied)](
                                svp::exec::FrameReader& reader, svp::exec::FrameWriter& writer,
                                svp::exec::remote::RemoteStream& stream) {
    // HELLO carries this pairing's proof; HELLO_ACK's worker id is learned.
    svp::exec::worker::ProvingFrameWriter proving(writer,
                                                  svp::exec::worker::prove_pairing(stream, key));
    svp::exec::worker::AckObservingFrameReader learning(
        reader, [&key](const svp::exec::worker::WorkerHelloAck& ack) {
          svp::exec::worker::default_worker_id_book().learn(key.pairing_id, ack.worker_id);
        });
    const SuppliedSession session =
        supply_worker_session(learning, proving, *supplies, [&stream] { stream.cancel(); });
    watch->observed(session.ack);
    if (on_supplied) {
      on_supplied(session.stats);
    }
  };
  options.before_connect = [supplies, watch, key](const std::function<bool()>& stop_requested) {
    if (const std::optional<svp::exec::worker::WorkerHelloAck> due = watch->take_due()) {
      watch->after_wait(await_worker_runtime_switch(key, supplies->hello, supplies->runtime,
                                                    *due, stop_requested, {}),
                        *due);
    }
  };
  return options;
}

}  // namespace svp::builder::workers
