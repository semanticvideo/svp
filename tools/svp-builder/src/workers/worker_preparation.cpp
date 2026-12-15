#include "worker_preparation.hpp"
#include "silence_watch.hpp"

#include "calibration_progress.hpp"
#include "supply_measure.hpp"
#include "supply_progress.hpp"
#include "worker_cap.hpp"
#include "worker_reach.hpp"
#include "worker_restart.hpp"
#include "svp/builder/build_participation.hpp"
#include "svp/exec/remote/remote_error.hpp"
#include "svp/exec/worker/worker_connection.hpp"
#include "svp/exec/worker/worker_error.hpp"

#include <atomic>
#include <future>
#include <iostream>
#include <sstream>
#include <thread>

namespace svp::builder::workers {
namespace {

using namespace svp::exec::worker;
namespace remote = svp::exec::remote;

// Ctrl-C and a failure of the build's own both stop preparation.
constexpr auto kPreparationCancelled = "the build ended before it was ready";

struct WorkerOutcome {
  CoordinatorPairingRecord record;
  bool ready = false;
  std::string problem;
  std::string detail;
  // For the run report (build_participation.hpp): where this Mac reached it,
  // what its preparation's supply sent, and whether that supply was cut
  // off because the worker stopped moving (stall_limits.hpp).
  std::string address;
  WorkerTransfer transfer;
  bool cut_off = false;
};

std::string worker_name(const CoordinatorPairingRecord& record) {
  return record.key.pairing_id + " (" +
         (record.worker.ssh_target.empty() ? record.worker.join_id : record.worker.ssh_target) +
         ")";
}

std::string seconds_since(std::chrono::steady_clock::time_point start) {
  std::ostringstream out;
  out.precision(1);
  out << std::fixed
      << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << " s";
  return out.str();
}

// Like a RemoteExecutor session (remote_executor.hpp), keeps trying for the
// reconnect window: a worker whose job launchd just (re)started can be
// advertised before it accepts connections. Authentication failures end at
// once; waiting does not change who holds the secret.
std::unique_ptr<WorkerConnection> connect_within_window(
    const remote::PairingKey& key, const svp::exec::CancellationToken& cancellation) {
  const auto give_up =
      std::chrono::steady_clock::now() + remote::kDefaultReconnectWindow;
  while (true) {
    try {
      return connect_to_worker(key);
    } catch (const remote::RemoteTransportError& error) {
      if (error.code() == remote::RemoteErrorCode::authentication_failed ||
          cancellation.requested() ||
          std::chrono::steady_clock::now() + remote::kDefaultReconnectPause >= give_up) {
        throw;
      }
    }
    std::this_thread::sleep_for(remote::kDefaultReconnectPause);
    if (cancellation.requested()) {
      throw std::runtime_error("build cancelled");
    }
  }
}

WorkerOutcome prepare_worker(const WorkerPreparation& plan, const svp::exec::CancellationToken& cancellation,
                             WorkerSupplyProgress* progress, WorkerCalibrationProgress* calibration_progress,
                             std::size_t progress_index, SourceRelay* relay) {
  const auto& record = plan.records[progress_index];
  const auto& supplies = *plan.supplies;
  auto& release = *plan.release;
  WorkerOutcome outcome{.record = record};
  const auto start = std::chrono::steady_clock::now();
  // Set from the supply's stall guard thread, which has ended by the time
  // the supply returns or throws.
  std::atomic<bool> supply_cut{false};
  // Left however this worker's supply ends, so the relay never waits for it
  // (source_relay.hpp); a replacement begun later takes no part.
  std::uint64_t relayed_so_far = 0;
  SourceRelaySeat seat(
      relay != nullptr && progress_index < relay->members() ? relay : nullptr, progress_index,
      [&relayed_so_far, progress, progress_index](std::uint64_t received) {
        if (progress != nullptr && received > relayed_so_far) {
          progress->sent(progress_index, received - relayed_so_far);
        }
        relayed_so_far = std::max(relayed_so_far, received);
      });
  try {
    // The calibration sessions use generated clips. Run them independently
    // of the relay. A pending service upgrade must instead close the supply
    // session and restart before it can accept calibration or work.
    const auto measure = [&](const WorkerHelloAck& hello) {
      auto measured = calibrate_worker(plan, progress_index, hello, cancellation);
      if (calibration_progress) calibration_progress->end(progress_index, measured.ready);
      if (measured.ready) {
        supply_event("calibrated", hello.worker_id);
        plan.live->calibrated(progress_index, std::move(measured.capacities));
      }
      return measured;
    };
    std::future<WorkerCalibration> measuring;
    const auto models_ready = [&](const WorkerHelloAck& hello) {
      if (!expected_switch(hello, runtime_offer(supplies.runtime))) {
        if (calibration_progress) calibration_progress->begin(progress_index);
        measuring = std::async(std::launch::async, measure, hello);
      }
    };
    WorkerHelloAck ack;
    TransferStats stats;
    std::string relay_note;
    std::string route;
    {
      const std::unique_ptr<WorkerConnection> connection =
          connect_within_window(outcome.record.key, cancellation);
      // Connecting can take the whole reconnect window; a build cancelled
      // meanwhile sends this worker nothing.
      if (cancellation.requested()) {
        outcome.problem = kPreparationCancelled;
        return outcome;
      }
      // The supply stall guard handles missing progress. Build cancellation
      // must also cut a connection that is still transferring normally.
      SilenceWatch watch(*connection->connection.stream, std::nullopt,
                         [&cancellation] { return cancellation.requested(); });
      route = remote::describe_route(connection->connection.route.route);
      outcome.address = remote::route_address(connection->connection.route.route);
      WorkerSessionClient client(*connection->reader, *connection->writer);
      // A worker that accepted HELLO may hold this build's source, also
      // when a transfer failed part way; one that refused holds nothing.
      SuppliedSession session;
      try {
        // With progress, the copy is reported as it goes (supply_progress.hpp);
        // the frames sent are the same.
        session = supply_reporting_progress(
            [&seat, &connection, &supply_cut, &models_ready](svp::exec::FrameReader& reader,
                                              svp::exec::FrameWriter& writer,
                                              const WorkerSupplies& with) {
              return supply_worker_session(
                  reader, writer, with,
                  [&connection, &supply_cut] {
                    supply_cut = true;
                    connection->connection.stream->cancel();
                  },
                  &seat, models_ready);
            },
            *connection->reader, *connection->writer, supplies, progress, progress_index);
      } catch (const WorkerError& error) {
        if (error.code() != WorkerErrorCode::refused) {
          release.add_worker(outcome.record);
        }
        throw;
      } catch (...) {
        release.add_worker(outcome.record);
        throw;
      }
      release.add_worker(outcome.record);
      ack = session.ack;
      stats = session.stats;
      outcome.transfer = worker_transfer_of(stats);
      relay_note = session.relay_note;
      client.shutdown();
    }
    supply_event("source_confirmed", ack.worker_id);
    if (!measuring.valid() && calibration_progress) calibration_progress->begin(progress_index);
    // A runtime this worker's service will move to (pushed now, or by
    // another coordinator) restarts it once this session has ended; wait for
    // it, so the build that delivered the update keeps the worker.
    std::string restart_note;
    if (const std::optional<WorkerHelloAck> restarted = await_worker_runtime_switch(
            outcome.record.key, supplies.hello, supplies.runtime, ack, [&cancellation] { return cancellation.requested(); },
            [&restart_note](const std::string& line) { restart_note = line; })) {
      ack = *restarted;
    }
    std::ostringstream detail;
    detail << "via " << route << ", sent " << format_bytes(stats.bytes_sent) << " ("
           << (stats.runtime_pushed ? "runtime, " : "") << stats.model_bundles_pushed.size()
           << " model bundle(s), " << stats.blobs_sent << " blob(s))";
    if (stats.bytes_relayed > 0) {
      detail << ", received " << format_bytes(stats.bytes_relayed) << " by relay";
    }
    if (!relay_note.empty()) {
      detail << ", " << relay_note;
    }
    if (!restart_note.empty()) {
      detail << ", " << restart_note;
    }
    auto measured = measuring.valid() ? measuring.get() : measure(ack);
    if (!measured.ready) {
      outcome.problem = measured.problem;
      return outcome;
    }
    outcome.ready = true;
    detail << measured.detail;
    supply_event("ready", ack.worker_id);
    detail << ", ready in " << seconds_since(start);
    outcome.detail = detail.str();
    plan.live->verified(progress_index);
  } catch (const std::exception& error) {
    outcome.ready = false;
    outcome.problem = cancellation.requested() ? kPreparationCancelled : error.what();
    outcome.cut_off = supply_cut && !cancellation.requested();
  }
  return outcome;
}

// How `outcome`'s worker took part, for the run report.
void record_worker_outcome(BuildParticipation& participation, const WorkerOutcome& outcome) {
  const std::string& pairing_id = outcome.record.key.pairing_id;
  if (!outcome.address.empty()) {
    participation.worker_reached(pairing_id, outcome.address);
  }
  participation.worker_supplied(pairing_id, outcome.transfer);
  if (outcome.ready) {
    participation.worker_outcome(pairing_id, MacOutcome::used, outcome.detail);
  } else {
    participation.worker_outcome(
        pairing_id, outcome.cut_off ? MacOutcome::cut_off : MacOutcome::not_ready,
        outcome.problem);
  }
}

}  // namespace

void prepare_workers(const WorkerPreparation& plan) {
  struct Finish {
    LiveWorkers& live;
    ~Finish() { live.finish(); }
  } finish{*plan.live};
  const auto& records = plan.records;
  const auto& supplies = plan.supplies;
  const auto& participation = plan.participation;
  const auto& options = plan.options;
  const auto log = [&](const std::string& line) {
    if (!options.quiet) std::cerr << "svp-builder: " << line << "\n";
  };
  const svp::exec::CancellationToken never_cancelled;
  const auto& cancellation = plan.token ? *plan.token : never_cancelled;
  std::optional<WorkerSupplyProgress> supply_progress;
  std::optional<WorkerCalibrationProgress> calibration_progress;
  // The workers' copies are reported as the worker_supply stage, which
  // closes when the supply of the last worker started has ended. Under
  // --max-workers it counts the workers tried first; a replacement adds its
  // share when it starts, and a pairing never started is not counted. While
  // fewer than N of the workers tried were supplied, it also waits until
  // the fill has returned, since a replacement may still begin; once N
  // were, it closes at the last supply's end, as without a cap.
  if (plan.sink && !records.empty()) {
    std::uint64_t bytes_per_worker = 0;
    for (const BlobSource& blob : supplies->blobs) {
      bytes_per_worker += blob.ref.bytes;
    }
    supply_progress.emplace(
        *plan.sink, bytes_per_worker, records.size(),
        workers_started_first(records.size(), options.max_workers),
        WorkerSupplyProgress::Hooks{.cancelled = [&cancellation] {
          return cancellation.requested();
        }});
    supply_progress->start();
    calibration_progress.emplace(*plan.sink, records.size(),
                                 WorkerCalibrationProgress::Hooks{.cancelled = [&cancellation] {
                                   return cancellation.requested();
                                 }});
  }
  WorkerSupplyProgress* const progress = supply_progress ? &*supply_progress : nullptr;
  WorkerCalibrationProgress* const calibrating =
      calibration_progress ? &*calibration_progress : nullptr;

  // The workers started first pass the source along a chain, so this Mac
  // sends it once (source_relay.hpp); a replacement is sent its own copy.
  std::vector<BlobRef> relayed;
  for (const BlobSource& blob : supplies->blobs) {
    relayed.push_back(blob.ref);
  }
  SourceRelay relay(workers_started_first(records.size(), options.max_workers),
                    std::move(relayed),
                    [&log](const std::string& line) { log("--distributed: " + line); });

  // Workers are prepared in parallel with each other and with this Mac's
  // own calibration, in pairing id order. With --max-workers N, at most N
  // at a time, and a worker that turns out not to be ready is replaced by
  // the next pairing until N are ready (worker_cap.hpp): a pairing never
  // started gets no build session and no copy of the source.
  std::vector<std::optional<WorkerOutcome>> prepared(records.size());
  const PreparedWorkers chosen = [&] {
    try {
      // However the fill returns, no worker begins after it: a stage still
      // waiting for a replacement closes then.
      struct NoMoreWorkersOnExit {
        WorkerSupplyProgress* progress;
        WorkerCalibrationProgress* calibrating;
        ~NoMoreWorkersOnExit() {
          try {
            if (progress != nullptr) {
              progress->no_more_workers();
            }
          } catch (...) {
          }
          try {
            if (calibrating != nullptr) {
              calibrating->no_more_workers();
            }
          } catch (...) {
          }
        }
      };
      const NoMoreWorkersOnExit no_more_workers{progress, calibrating};
      return prepare_paired_workers(records, options.max_workers, [&](std::size_t index) {
        // A replacement scheduled as the build was cancelled is not
        // connected or supplied. True only stops the fill: the worker is
        // recorded as not used.
        if (cancellation.requested()) {
          // Nor does it take part in the source relay: no member waits for it.
          relay.leave(index);
          prepared[index] =
              WorkerOutcome{.record = records[index], .problem = kPreparationCancelled};
          return true;
        }
        // A replacement is counted from now; the workers tried first
        // already are.
        if (progress != nullptr) {
          progress->begin(index);
        }
        // A worker that never reached its supply (it could not be reached),
        // or whose preparation threw anything, ends it here when this
        // returns; one whose supply ended is not counted twice. Progress
        // never fails a worker.
        const SupplyEndedOnExit supply_ended(progress, index);
        // A calibration that threw must also be closed.
        const CalibrationEndedOnExit calibration_ended(calibrating, index);
        // Whatever prepare_worker throws leaves this worker not used, never
        // an empty entry (worker_cap.hpp).
        prepared[index] = outcome_or_problem<WorkerOutcome>(
            [&] {
              return prepare_worker(plan, cancellation, progress, calibrating, index, &relay);
            },
            [&](const std::string& why) {
              return WorkerOutcome{.record = records[index], .problem = why};
            });
        if (!prepared[index]->ready) plan.live->failed(index);
        // A cancelled build starts no more workers.
        return prepared[index]->ready || cancellation.requested();
      }, [&relay](std::size_t index) {
        // A worker whose preparation never starts takes no part in the
        // source relay either.
        relay.leave(index);
      }, &cancellation);
    } catch (...) {
      // The fill could not start every worker the stage counts, and those
      // will never report: the stage cannot finish on its own.
      if (progress != nullptr) {
        progress->abandon("could not start preparing every worker");
      }
      throw;
    }
  }();
  // Every worker started has returned and no_more_workers() has run, so the
  // stage has closed. If it has not (it counted a worker the fill never
  // started), it fails here rather than staying open; otherwise nothing.
  if (progress != nullptr) {
    progress->abandon("worker supply ended without closing");
  }
  supply_event("all_prepared");
  std::vector<WorkerOutcome> outcomes;
  for (const std::size_t index : chosen.prepared) {
    if (prepared[index]) {
      outcomes.push_back(std::move(*prepared[index]));
    } else {
      outcomes.push_back(WorkerOutcome{.record = records[index], .problem = "not prepared"});
    }
  }
  if (participation) {
    for (const WorkerOutcome& outcome : outcomes) {
      record_worker_outcome(*participation, outcome);
    }
    // Cancellation also stops the fill before every pairing is tried.
    const MacOutcome skipped = chosen.cancelled ? MacOutcome::not_ready : MacOutcome::over_cap;
    const std::string detail = chosen.cancelled ? kPreparationCancelled
                                               : chosen.left_out.value_or(std::string());
    for (std::size_t index = 0; index < records.size(); ++index) {
      if (std::find(chosen.prepared.begin(), chosen.prepared.end(), index) ==
          chosen.prepared.end()) {
        participation->worker_outcome(records[index].key.pairing_id, skipped, detail);
      }
    }
  }
  if (chosen.left_out && !cancellation.requested()) {
    log("--distributed: " + *chosen.left_out);
  }
  if (cancellation.requested()) {
    return;
  }
  std::size_t ready = 0;
  std::string problems;
  for (const WorkerOutcome& outcome : outcomes) {
    if (outcome.ready) {
      ++ready;
      log("worker " + worker_name(outcome.record) + ": " + outcome.detail);
    } else {
      log("warning: worker " + worker_name(outcome.record) + " is not used: " + outcome.problem);
      problems += "\n  " + worker_name(outcome.record) + ": " + outcome.problem;
    }
  }
  if (ready < options.require_workers) {
    // Under a cap, say so: the other pairings were never tried.
    const std::string of =
        options.max_workers > 0 && options.max_workers < records.size()
            ? std::to_string(options.max_workers) + " allowed by --max-workers (" +
                  std::to_string(outcomes.size()) + " of " + std::to_string(records.size()) +
                  " paired worker(s) tried)"
            : std::to_string(outcomes.size()) + " paired worker(s)";
    throw DistributedPreparationError("--require-workers " +
                                      std::to_string(options.require_workers) + ": only " +
                                      std::to_string(ready) + " of " + of + " are ready" +
                                      problems);
  }
  if (!outcomes.empty() && ready == 0) {
    log("warning: no worker is ready; OCR runs on this Mac only");
  }
}

}  // namespace svp::builder::workers
