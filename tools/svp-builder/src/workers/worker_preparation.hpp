#pragma once

#include "audio_calibration_runs.hpp"
#include "distributed_fleet.hpp"
#include "live_workers.hpp"
#include "svp/builder/build_participation.hpp"
#include "track_window_calibration_runs.hpp"

namespace svp::builder::workers {

inline WorkerTransfer worker_transfer_of(const svp::exec::worker::TransferStats& stats) {
  return WorkerTransfer{.bytes_received = stats.bytes_sent,
                        .bytes_relayed = stats.bytes_relayed,
                        .runtime_pushed = stats.runtime_pushed,
                        .model_bundles_pushed = stats.model_bundles_pushed};
}

struct TrackingCalibration {
  TrackWindowCalibrationSetup setup;
  std::shared_ptr<CalibrationClipFile> clip;
};

struct AudioCalibration {
  calibration::AudioCalibrationSetup setup;
  std::shared_ptr<CalibrationClipFile> clip;
};

// Owned by the asynchronous fill. Calibration clips can also be in use by
// this Mac, so their scratch directories live until both users have finished.
struct WorkerPreparation {
  DistributedFleetOptions options;
  std::vector<svp::exec::worker::CoordinatorPairingRecord> records;
  std::shared_ptr<const WorkerSupplies> supplies;
  OcrCalibrationSetup setup;
  calibration::DispatchedCalibrationSetup dispatched;
  std::optional<TrackingCalibration> tracking;
  AudioCalibration audio;
  std::shared_ptr<CalibrationClipFile> clip;
  CalibrationStore store;
  std::shared_ptr<BuildBlobRelease> release;
  std::shared_ptr<BuildProgressSink> sink;
  std::shared_ptr<BuildParticipation> participation;
  std::shared_ptr<LiveWorkers> live;
  const svp::exec::CancellationToken* token;
};

struct WorkerCalibration {
  bool ready = false;
  Capacities capacities;
  std::string detail;
  std::string problem;
};

WorkerCalibration calibrate_worker(const WorkerPreparation& plan, std::size_t index,
                                   const svp::exec::worker::WorkerHelloAck& ack,
                                   const svp::exec::CancellationToken& cancellation);

void prepare_workers(const WorkerPreparation& plan);

}  // namespace svp::builder::workers
