#include "supply_measure.hpp"
#include "distributed_fleet.hpp"

#include "audio_calibration_runs.hpp"
#include "fleet_executors.hpp"
#include "build_blob_release.hpp"
#include "coordinator_context.hpp"
#include "dispatched_calibration_runs.hpp"
#include "fleet_pairing.hpp"
#include "track_window_calibration_runs.hpp"

#include "calibration/audio_capacity_workloads.hpp"
#include "calibration/ocr_capacity_calibration.hpp"
#include "calibration/shared_capacity.hpp"
#include "progress_stage_scope.hpp"
#include "svp/audio/tasks/diarize_window.hpp"
#include "svp/builder/build_participation.hpp"
#include "svp/exec/worker/admission.hpp"
#include "svp/exec/worker/fleet_store.hpp"
#include "svp/exec/worker/host_facts.hpp"
#include "svp/exec/worker/local_load.hpp"
#include "svp/exec/worker/pairing_store.hpp"
#include "svp/exec/worker/worker_error.hpp"
#include "svp/vision/tasks/ocr_frame_batch_parameters.hpp"
#include "svp/vision/tasks/track_window_parameters.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <future>
#include <map>
#include <iostream>
#include <sstream>

namespace svp::builder::workers {
namespace {

using namespace svp::exec::worker;

// The dispatched vision work's calibration setup: the OCR work's PP-OCR, the
// vision models, and the decoder.
calibration::DispatchedCalibrationSetup dispatched_setup(const DistributedOcrWork& work) {
  return calibration::DispatchedCalibrationSetup{.pp_ocr = work.pp_ocr,
                                                 .pp_ocr_model_refs = work.model_refs,
                                                 .vision = work.vision,
                                                 .ffmpeg_build = work.ffmpeg_build};
}

std::string seconds_since(std::chrono::steady_clock::time_point start) {
  std::ostringstream out;
  out.precision(1);
  out << std::fixed
      << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() << " s";
  return out.str();
}

// This Mac's slots decline a task for memory as a worker does.
static_assert(kInsufficientMemoryDecline == kRejectInsufficientMemory);

// DistributedFleet::free_memory_for_slots, by the rules workers admit leases
// with (admission.hpp).
std::uint64_t free_memory_for_slots() {
  try {
    const AdmissionPolicy policy;
    const MemorySnapshot memory = sample_memory();
    if (static_cast<int>(memory.pressure) >= static_cast<int>(policy.refuse_at)) {
      return 0;
    }
    const std::uint64_t reserve = policy.reserve_bytes(detect_host_facts().physical_memory_bytes);
    return memory.available_bytes > reserve ? memory.available_bytes - reserve : 0;
  } catch (const WorkerError&) {
    return 0;
  }
}

// This build's in-process tasks, in this user's LocalLoad record (M6,
// local_load.hpp). While it lives this Mac also counts as coordinating a
// video, so the agent here takes no whole-video job from another Mac.
class RecordedLocalLoad final : public LocalTaskLoad {
 public:
  RecordedLocalLoad() { recorder_.add(kCoordinatingTaskType); }
  void started(std::string_view task_type) override { recorder_.add(task_type); }
  void finished(std::string_view task_type) override { recorder_.remove(task_type); }

 private:
  LocalLoadRecorder recorder_;
};

}  // namespace

PairedWorkerFleet::PairedWorkerFleet(DistributedFleetOptions options)
    : options_(std::move(options)), release_(std::make_shared<BuildBlobRelease>()) {}

// The build has ended (succeeded, failed, or cancelled) when its fleet is
// destroyed. Its worker sessions are closed first, so each worker's session
// processes let go of the source before it is released.
PairedWorkerFleet::~PairedWorkerFleet() {
  executors_.clear();
  release_->release([quiet = options_.quiet](const std::string& line) {
    if (!quiet) {
      std::cerr << "svp-builder: " << line << "\n";
    }
  });
}

DistributedFleet PairedWorkerFleet::prepare(const DistributedOcrWork& work) {
  const auto log = [this](const std::string& line) {
    if (!options_.quiet) {
      std::cerr << "svp-builder: " << line << "\n";
    }
  };
  const svp::exec::CancellationToken never_cancelled;
  const svp::exec::CancellationToken& cancellation =
      work.cancellation != nullptr ? *work.cancellation : never_cancelled;
  // The run report's record of the workers this build considers and what
  // each did; null when no report was asked for.
  const auto& participation = work.participation;
  // Every paired worker is considered; one this Mac cannot use at all is
  // not ready for `why`.
  const auto none_ready = [&participation](const std::vector<CoordinatorPairingRecord>& all,
                                           const std::string& why) {
    if (participation) {
      for (const CoordinatorPairingRecord& record : all) {
        participation->worker_outcome(record.key.pairing_id, MacOutcome::not_ready, why);
      }
    }
  };
  // The pipeline already opened worker_preparation before split planning.
  // Keep standalone callers able to report preparation too.
  ProgressStageScope standalone_preparation(work.progress_sink.get(),
                                             ProgressStageId::worker_preparation, &cancellation);
  auto& preparation = work.preparation ? *work.preparation : standalone_preparation;
  preparation.open();
  // From now until the build ends this Mac is coordinating (M6).
  const std::shared_ptr<LocalTaskLoad> local_load = std::make_shared<RecordedLocalLoad>();

  // What every worker is sent. If this Mac cannot assemble it (no pairing
  // store, no runtime manifest, a model bundle missing), no worker can be
  // used: the build runs on this Mac alone, unless --require-workers asks
  // for workers it cannot have.
  // A fleet coordinator first pairs the fleet's joinable workers it has not
  // paired yet (fleet_pairing.hpp), so a Mac installed with `worker install
  // --join` takes part in this build. A fleet problem is reported and never
  // keeps the build from the workers already paired.
  const auto pair_fleet_workers = [&](const PairingDirectory& pairings,
                                      const CoordinatorRuntime& runtime,
                                      const CoordinatorHello& hello) {
    try {
      const std::optional<FleetMembership> membership = load_fleet_membership(default_fleet_dir());
      if (!membership) {
        return;
      }
      std::ostringstream progress;
      const FleetPairingReport report = pair_joinable_fleet_workers(
          *membership, pairings, runtime.runtime_id, runtime.kind, hello, &progress);
      std::istringstream lines(progress.str());
      for (std::string line; std::getline(lines, line);) {
        log("--distributed: " + line);
      }
      for (const std::string& problem : report.problems) {
        log("warning: --distributed: fleet: " + problem);
      }
    } catch (const std::exception& error) {
      log(std::string("warning: --distributed: fleet pairing skipped: ") + error.what());
    }
  };

  std::vector<CoordinatorPairingRecord> records;
  auto supplies = std::make_shared<WorkerSupplies>();
  try {
    const PairingDirectory pairings(default_coordinator_pairings_dir());
    supplies->runtime = locate_coordinator_runtime(current_executable());
    supplies->hello = make_coordinator_hello(supplies->runtime, work.thread_plan,
                                             model_set_summary(work.model_cache_root));
    pair_fleet_workers(pairings, supplies->runtime, supplies->hello);
    records = load_coordinator_pairings(pairings);
    if (participation) {
      for (const CoordinatorPairingRecord& record : records) {
        participation->consider_worker(record.key.pairing_id);
      }
    }
    std::vector<std::string> model_ids;
    for (const svp::exec::TaskModelRef& ref : work.model_refs) {
      model_ids.push_back(ref.model_id);
    }
    // The tracking windows' detector, depth, and embedding bundles (M4).
    if (work.tracking) {
      for (const svp::exec::TaskModelRef& ref : work.tracking->model_refs) {
        if (std::find(model_ids.begin(), model_ids.end(), ref.model_id) == model_ids.end()) {
          model_ids.push_back(ref.model_id);
        }
      }
    }
    // The dispatched vision work's models (M4).
    for (const std::optional<DistributedOnnxWork>* onnx :
         {&work.vision.text_embeddings, &work.vision.keyframe_embeddings, &work.vision.depth}) {
      if (*onnx && std::find(model_ids.begin(), model_ids.end(), (*onnx)->model_ref.model_id) ==
                       model_ids.end()) {
        model_ids.push_back((*onnx)->model_ref.model_id);
      }
    }
    // The audio work's models (M5).
    std::vector<svp::exec::TaskModelRef> audio_refs = work.audio.asr_model_refs;
    if (work.audio.diarization_model_ref) {
      audio_refs.push_back(*work.audio.diarization_model_ref);
    }
    for (const svp::exec::TaskModelRef& ref : audio_refs) {
      if (std::find(model_ids.begin(), model_ids.end(), ref.model_id) == model_ids.end()) {
        model_ids.push_back(ref.model_id);
      }
    }
    supplies->models = prepare_model_bundles(work.model_cache_root, model_ids);
    supplies->blobs = {BlobSource{.ref = BlobRef{.blake3 = work.source.blake3,
                                                 .bytes = work.source.bytes},
                                  .file = work.source_path}};
    release_->set_hello(supplies->hello);
    release_->add_blob(supplies->blobs.front().ref);
  } catch (const std::exception& error) {
    preparation.fail(error.what());
    none_ready(records, std::string("cannot prepare workers: ") + error.what());
    if (options_.require_workers > 0) {
      throw DistributedPreparationError("--require-workers " +
                                        std::to_string(options_.require_workers) +
                                        ": cannot prepare workers: " + error.what());
    }
    log(std::string("warning: --distributed: cannot prepare workers (") + error.what() +
        "); OCR runs on this Mac only");
    // As a build without measurements runs (kLocalOnlyOcrBatchSlots).
    DistributedFleet alone{.workers = {}, .coordinator_ocr_slots = 1, .seconds_per_sample = {}};
    alone.local_load = local_load;
    return alone;
  }

  const OcrCalibrationSetup setup{.pp_ocr = work.pp_ocr,
                                  .model_refs = work.model_refs,
                                  .ffmpeg_path = work.ffmpeg_path,
                                  .ffmpeg_build = work.ffmpeg_build};
  const calibration::DispatchedCalibrationSetup dispatched = dispatched_setup(work);
  auto shared_clip = std::make_shared<CalibrationClipFile>(work.ffmpeg_path);
  auto& clip = *shared_clip;
  std::optional<TrackingCalibration> tracking;
  if (work.tracking) {
    tracking.emplace();
    tracking->setup = TrackWindowCalibrationSetup{.options = work.tracking->options,
                                                  .model_refs = work.tracking->model_refs,
                                                  .model_cache_root = work.model_cache_root,
                                                  .ffmpeg_path = work.ffmpeg_path,
                                                  .ffmpeg_build = work.ffmpeg_build};
    tracking->clip = track_window_calibration_clip_file(tracking->setup);
  }
  AudioCalibration audio;
  audio.setup = calibration::AudioCalibrationSetup{.audio = work.audio,
                                                   .thread_plan = work.thread_plan,
                                                   .sherpa_library = {}};
  if (audio.setup.audio.diarization_model_ref) {
    // Named without loading it: sherpa-onnx must not load in this process
    // before the build's own ONNX Runtime models. Workers refuse windows
    // from another library, so without one there are no windows to send.
    if (const std::optional<std::string> library =
            svp::audio::tasks::expected_sherpa_library_identity()) {
      audio.setup.sherpa_library = *library;
    } else {
      audio.setup.audio.diarization_model_ref.reset();
    }
  }
  audio.clip = std::make_shared<CalibrationClipFile>(
      work.ffmpeg_path, calibration::write_speech_calibration_clip);
  const CalibrationStore store;
  const std::string runtime_id = svp::exec::blake3_prefixed(supplies->runtime.runtime_id);

  if (records.empty()) {
    log("--distributed: no paired workers (pair one with `svp-builder workers pair "
        "<user>@<host>`); OCR runs on this Mac only");
  } else if (!supplies->hello.thread_plan_host_independent) {
    // Every worker would refuse it (plan §3.5); say why once.
    log("warning: --distributed: this build's thread plan leaves a thread count to each "
        "Mac, so its output could depend on which Mac ran a task; OCR runs on this Mac only");
    none_ready(records, "this build's thread plan leaves a thread count to each Mac");
    records.clear();
  }
  preparation.complete(std::to_string(records.size()) + " worker(s) to supply");

  // This Mac's own measurement of one task type, through `ensure` (one of
  // the ensure_coordinator_* calls, given the hook it calls just before
  // measuring): the coordinator_calibration stage, named by the type, opens
  // only once a measurement starts, so a stored measurement reports
  // nothing. It closes when the measurement ends, failed when it throws or
  // the build was cancelled. Returns what `ensure` returns and rethrows what
  // it throws.
  const auto calibrating_this_mac = [&work, &cancellation](std::string_view type,
                                                               const auto& ensure) {
    ProgressStageScope stage(work.progress_sink.get(), ProgressStageId::coordinator_calibration,
                             &cancellation);
    const std::string name(type);
    try {
      auto outcome = ensure(std::function<void()>([&stage, &name] { stage.open(name); }));
      stage.complete(name);
      return outcome;
    } catch (const std::exception& error) {
      stage.fail(name + ": " + error.what());
      throw;
    }
  };

  auto live = std::make_shared<LiveWorkers>(records.size(), options_.max_workers > 0);
  const WorkerPreparation plan{options_, records, supplies, setup, dispatched, tracking, audio,
                               shared_clip, store, release_, work.progress_sink, participation,
                               live, work.cancellation};
  DistributedFleet fleet;
  if (!records.empty() || options_.require_workers) {
    fleet.supply = std::async(std::launch::async, prepare_workers, plan).share();
  }
  supply_event("local_calibration");
  const auto coordinator_start = std::chrono::steady_clock::now();
  fleet.local_load = local_load;
  fleet.free_memory_for_slots = free_memory_for_slots;
  try {
    const CalibrationOutcome local = calibrating_this_mac(
        svp::vision::tasks::kOcrFrameBatchTaskType,
        [&](const std::function<void()>& on_measure) {
          return ensure_coordinator_calibration(setup, runtime_id, clip, store, cancellation,
                                                on_measure);
        });
    // The record was measured on an otherwise idle Mac, possibly long ago:
    // never run more slots than the memory free right now admits (the same
    // bound the sweep used).
    const svp::exec::worker::HostFacts host = svp::exec::worker::detect_host_facts();
    const std::size_t admitted_now = calibration::ocr_calibration_max_slots(
        svp::exec::worker::sample_memory().available_bytes,
        svp::exec::worker::AdmissionPolicy{}.reserve_bytes(host.physical_memory_bytes),
        host.logical_cpus);
    fleet.coordinator_ocr_slots = std::min(local.ocr.slots, admitted_now);
    fleet.seconds_per_sample = local.ocr.seconds_per_frame;
    log("this Mac: " + std::string(local.measured ? "calibrated now: " : "calibration: ") +
        describe_calibration(local.ocr) +
        (local.measured ? ", in " + seconds_since(coordinator_start) : std::string()));
  } catch (const std::exception& error) {
    // Measuring this Mac failed (its OCR cannot run at all); the build's own
    // OCR tasks will report why. One slot is how a build without
    // measurements runs (kLocalOnlyOcrBatchSlots).
    fleet.coordinator_ocr_slots = 1;
    log(std::string("warning: could not calibrate this Mac's OCR capacity: ") + error.what());
  }
  // The dispatched vision types this Mac measured; a type it cannot measure
  // is not dispatched, and its stage does its work itself as a local build
  // does.
  for (const std::string& type : calibration::dispatched_task_types(work.vision)) {
    try {
      const auto type_start = std::chrono::steady_clock::now();
      const CapacityOutcome capacity =
          calibrating_this_mac(type, [&](const std::function<void()>& on_measure) {
            return ensure_coordinator_capacity(type, dispatched, runtime_id, clip, store,
                                               work.model_cache_root, work.ffmpeg_path,
                                               cancellation, on_measure);
          });
      // As for OCR: never more slots than the memory free right now admits.
      const svp::exec::worker::HostFacts host = svp::exec::worker::detect_host_facts();
      const std::size_t admitted_now = calibration::capacity_max_slots(
          svp::exec::worker::sample_memory().available_bytes,
          svp::exec::worker::AdmissionPolicy{}.reserve_bytes(host.physical_memory_bytes),
          host.logical_cpus, calibration::dispatched_task_peak_rss_mb(type));
      fleet.dispatched_capacity[type] =
          DispatchedTypeCapacity{.coordinator_slots = std::min(capacity.capacity.slots, admitted_now),
                                 .seconds_per_item = capacity.capacity.seconds_per_item,
                                 .calibrated_peak_rss_mb =
                                     calibration::dispatched_task_peak_rss_mb(type)};
      log("this Mac: " + std::string(capacity.measured ? "calibrated now: " : "calibration: ") +
          describe_capacity(type, capacity.capacity) +
          (capacity.measured ? ", in " + seconds_since(type_start) : std::string()));
    } catch (const std::exception& error) {
      log("warning: " + type + " is not dispatched: could not calibrate this Mac: " +
          error.what());
    }
  }

  calibration::add_shared_capacities(fleet.dispatched_capacity);

  // The audio types on this Mac (M5). asr.chunk_batch is measured now;
  // diarize.window loads sherpa-onnx, which must not load in this process
  // before the build's own ONNX Runtime models, so it is measured in the
  // diarization stage, once sherpa-onnx is loaded there (measure_in_stage);
  // after `workers sync` (workers_calibration_command.hpp) its stored record
  // is current and the stage only reads it.
  const auto admitted_audio_slots = [](std::string_view type, std::size_t measured) {
    const svp::exec::worker::HostFacts host = svp::exec::worker::detect_host_facts();
    return std::min(measured,
                    calibration::capacity_max_slots(
                        svp::exec::worker::sample_memory().available_bytes,
                        svp::exec::worker::AdmissionPolicy{}.reserve_bytes(
                            host.physical_memory_bytes),
                        host.logical_cpus, calibration::audio_task_peak_rss_mb(type)));
  };
  for (const std::string& type : calibration::audio_task_types(audio.setup.audio)) {
    if (type == svp::audio::tasks::kDiarizeWindowTaskType) {
      continue;
    }
    try {
      const auto type_start = std::chrono::steady_clock::now();
      const CapacityOutcome capacity =
          calibrating_this_mac(type, [&](const std::function<void()>& on_measure) {
            return ensure_coordinator_audio_capacity(type, audio.setup, runtime_id, *audio.clip,
                                                     store, work.model_cache_root, cancellation,
                                                     on_measure);
          });
      fleet.dispatched_capacity[type] =
          DispatchedTypeCapacity{.coordinator_slots = admitted_audio_slots(type, capacity.capacity.slots),
                                 .seconds_per_item = capacity.capacity.seconds_per_item,
                                 .asr_costs = capacity.capacity.asr_costs,
                                 .calibrated_peak_rss_mb =
                                     calibration::audio_task_peak_rss_mb(type)};
      log("this Mac: " + std::string(capacity.measured ? "calibrated now: " : "calibration: ") +
          describe_capacity(type, capacity.capacity) +
          (capacity.measured ? ", in " + seconds_since(type_start) : std::string()));
    } catch (const std::exception& error) {
      log("warning: " + type + " is not dispatched: could not calibrate this Mac: " +
          error.what());
    }
  }
  if (audio.setup.audio.diarization_model_ref) {
    fleet.measure_in_stage =
        [audio, runtime_id, model_cache = work.model_cache_root, quiet = options_.quiet,
         admitted_audio_slots](std::string_view type) -> std::optional<DispatchedTypeCapacity> {
      if (type != svp::audio::tasks::kDiarizeWindowTaskType) {
        return std::nullopt;
      }
      calibration::AudioCalibrationSetup setup = audio.setup;
      const std::optional<std::string> loaded = svp::audio::tasks::loaded_sherpa_library_identity();
      if (!loaded) {
        return std::nullopt;
      }
      // The workers were calibrated, and run windows, against the library
      // named before it loaded. If this process loaded another one (the
      // first candidate failed to load), every window would carry an
      // identity the workers' calibration never saw: map them here instead,
      // as a build without workers does.
      if (*loaded != audio.setup.sherpa_library) {
        if (!quiet) {
          std::cerr << "svp-builder: warning: " << type
                    << " is not dispatched: this Mac loaded sherpa-onnx " << *loaded
                    << ", not the library " << audio.setup.sherpa_library
                    << " the workers were calibrated for\n";
        }
        return std::nullopt;
      }
      try {
        const auto type_start = std::chrono::steady_clock::now();
        const svp::exec::CancellationToken never_cancelled;
        const CalibrationStore store;
        const CapacityOutcome capacity = ensure_coordinator_audio_capacity(
            type, setup, runtime_id, *audio.clip, store, model_cache, never_cancelled);
        if (!quiet) {
          std::cerr << "svp-builder: this Mac: "
                    << (capacity.measured ? "calibrated now: " : "calibration: ")
                    << describe_capacity(type, capacity.capacity)
                    << (capacity.measured ? ", in " + seconds_since(type_start) : std::string())
                    << "\n";
        }
        return DispatchedTypeCapacity{
            .coordinator_slots = admitted_audio_slots(type, capacity.capacity.slots),
            .seconds_per_item = capacity.capacity.seconds_per_item,
            .calibrated_peak_rss_mb = calibration::audio_task_peak_rss_mb(type)};
      } catch (const std::exception& error) {
        if (!quiet) {
          std::cerr << "svp-builder: warning: " << type
                    << " is not dispatched: could not calibrate this Mac: " << error.what()
                    << "\n";
        }
        return std::nullopt;
      }
    };
  }

  if (tracking) {
    const auto tracking_start = std::chrono::steady_clock::now();
    try {
      const CapacityOutcome local = calibrating_this_mac(
          svp::vision::tasks::kTrackWindowTaskType,
          [&](const std::function<void()>& on_measure) {
            return ensure_coordinator_track_window_calibration(
                tracking->setup, runtime_id, *tracking->clip, cancellation, on_measure);
          });
      // This Mac's in-process windows are not checked against memory one by
      // one (but while an oversized task runs: engine/local_slot_memory.hpp):
      // run no more at once than the memory free now admits for the build's
      // largest window (workers check each lease against their memory).
      const svp::exec::worker::HostFacts host = svp::exec::worker::detect_host_facts();
      const std::size_t admitted_now = calibration::capacity_max_slots(
          svp::exec::worker::sample_memory().available_bytes,
          svp::exec::worker::AdmissionPolicy{}.reserve_bytes(host.physical_memory_bytes),
          host.logical_cpus, work.tracking->window_peak_rss_mb);
      fleet.coordinator_tracking_slots = std::min(local.capacity.slots, admitted_now);
      fleet.seconds_per_tracking_frame = local.capacity.seconds_per_item;
      log("this Mac: " + std::string(local.measured ? "tracking calibrated now: " : "tracking: ") +
          describe_track_window_calibration(local.capacity) +
          (local.measured ? ", in " + seconds_since(tracking_start) : std::string()));
    } catch (const std::exception& error) {
      // The build's own window tasks will report why tracking cannot run
      // here. One slot is how a build without measurements runs
      // (kCoordinatorTrackWindowSlotsWithoutMeasurement).
      fleet.coordinator_tracking_slots = 1;
      log(std::string("warning: could not calibrate this Mac's tracking capacity: ") +
          error.what());
    }
  }

  supply_event("local_calibrated");
  if (fleet.supply.valid()) {
    if (!live->wait_for_minimum(options_.require_workers)) fleet.supply.get();
    if (!cancellation.requested()) attach_fleet_executors(plan, fleet, executors_);
  }
  return fleet;
}

}  // namespace svp::builder::workers
