#include "worker_preparation.hpp"

#include "calibration/shared_capacity.hpp"
#include "supply_measure.hpp"
#include "svp/vision/tasks/ocr_frame_batch_parameters.hpp"
#include "svp/vision/tasks/track_window_parameters.hpp"

#include <sstream>

namespace svp::builder::workers {

WorkerCalibration calibrate_worker(const WorkerPreparation& plan, std::size_t index,
                                   const svp::exec::worker::WorkerHelloAck& ack,
                                   const svp::exec::CancellationToken& cancellation) {
  const auto& record = plan.records.at(index);
  const auto& supplies = *plan.supplies;
  const auto& setup = plan.setup;
  const auto& dispatched = plan.dispatched;
  const auto& tracking = plan.tracking;
  const auto& audio = plan.audio;
  auto& clip = *plan.clip;
  const auto& store = plan.store;
  WorkerCalibration outcome;
  std::ostringstream detail;
  supply_event("calibration", ack.worker_id);
  std::string problems;
  try {
    const CalibrationOutcome calibration = ensure_worker_calibration(
        record.key, supplies, ack, setup, clip, store, cancellation);
    outcome.capacities[std::string(svp::vision::tasks::kOcrFrameBatchTaskType)] =
        {.slots = calibration.ocr.slots, .seconds_per_item = calibration.ocr.seconds_per_frame};
    detail << ", " << (calibration.measured ? "calibrated now: " : "calibration: ")
           << describe_calibration(calibration.ocr);
  } catch (const std::exception& error) {
    problems = std::string("OCR calibration: ") + error.what();
    detail << ", takes no OCR (calibration failed: " << error.what() << ")";
  }
  // A type this worker cannot measure is left to the other executors.
  for (const std::string& type : calibration::dispatched_task_types(dispatched.vision)) {
    try {
      const CapacityOutcome capacity =
          ensure_worker_capacity(record.key, supplies, ack, type, dispatched, clip,
                                 setup.ffmpeg_path, store, cancellation);
      outcome.capacities[type] = {.slots = capacity.capacity.slots,
                                           .seconds_per_item = capacity.capacity.seconds_per_item};
      detail << "; " << (capacity.measured ? "calibrated now: " : "")
             << describe_capacity(type, capacity.capacity);
    } catch (const std::exception& error) {
      detail << "; " << type << " not used: " << error.what();
    }
  }
  calibration::add_shared_capacities(outcome.capacities);
  // The audio types (M5), on the speech clip.
  for (const std::string& type : calibration::audio_task_types(audio.setup.audio)) {
    try {
      const CapacityOutcome capacity =
          ensure_worker_audio_capacity(record.key, supplies, ack, type, audio.setup,
                                       *audio.clip, store, cancellation);
      outcome.capacities[type] = {.slots = capacity.capacity.slots,
                                           .seconds_per_item = capacity.capacity.seconds_per_item,
                                           .asr_costs = capacity.capacity.asr_costs};
      detail << "; " << (capacity.measured ? "calibrated now: " : "")
             << describe_capacity(type, capacity.capacity);
    } catch (const std::exception& error) {
      detail << "; " << type << " not used: " << error.what();
    }
  }
  if (tracking) {
    try {
      const CapacityOutcome capacity = ensure_worker_track_window_calibration(
          record.key, supplies, ack, tracking->setup, *tracking->clip, cancellation);
      outcome.capacities[std::string(svp::vision::tasks::kTrackWindowTaskType)] =
          {.slots = capacity.capacity.slots, .seconds_per_item = capacity.capacity.seconds_per_item};
      detail << "; " << (capacity.measured ? "tracking calibrated now: " : "tracking: ")
             << describe_track_window_calibration(capacity.capacity);
    } catch (const std::exception& error) {
      problems += std::string(problems.empty() ? "" : "; ") + "tracking calibration: " +
                  error.what();
      detail << "; " << svp::vision::tasks::kTrackWindowTaskType
             << " not used: " << error.what();
    }
  }
  outcome.ready = !outcome.capacities.empty();
  outcome.detail = detail.str();
  outcome.problem = std::move(problems);
  return outcome;
}

}  // namespace svp::builder::workers
