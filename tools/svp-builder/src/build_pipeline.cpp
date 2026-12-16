#include "svp/builder/build_pipeline.hpp"
#include "svp/builder/build_participation.hpp"
#include "svp/builder/build_progress.hpp"
#include "svp/builder/build_thread_plan.hpp"
#include "svp/builder/model_cache_preflight.hpp"

#include "audio_stage.hpp"
#include "build_frame_plan.hpp"
#include "build_interrupt.hpp"
#include "build_pipeline_internal.hpp"
#include "engine/build_assembly.hpp"
#include "engine/build_inputs_digest.hpp"
#include "engine/build_journal_session.hpp"
#include "engine/committed_stage_results.hpp"
#include "engine/build_audio_dispatch.hpp"
#include "engine/build_vision_dispatch.hpp"
#include "engine/distributed_audio_work.hpp"
#include "svp/audio/tasks/asr_chunk_batch.hpp"
#include "engine/distributed_vision_work.hpp"
#include "engine/local_load_executor.hpp"
#include "engine/local_slot_memory.hpp"
#include "engine/memory_admitting_executor.hpp"
#include "engine/ocr_batch_observer.hpp"
#include "engine/ocr_execution_policy.hpp"
#include "engine/build_task_graph.hpp"
#include "engine/ocr_frame_batch_plan.hpp"
#include "engine/tracking_execution_policy.hpp"
#include "engine/tracking_window_plan.hpp"
#include "engine/tracking_window_progress.hpp"
#include "engine/stage_output_access.hpp"
#include "engine/stage_task_environment.hpp"
#include "engine/stage_task_plan.hpp"
#include "engine/stage_task_registry.hpp"
#include "engine/stage_tasks.hpp"
#include "engine/staging_capture_check.hpp"
#include "engine/whole_stage_scheduler_policy.hpp"
#include "package_final_stages.hpp"
#include "progress_stage_scope.hpp"
#include "runtime_tools_json.hpp"
#include "source_audio_decoders.hpp"
#include "source_fingerprint_progress.hpp"
#include "staging_cleanup.hpp"
#include "svp/audio/sherpa_diarization.hpp"
#include "svp/audio/whisper_model.hpp"
#include "svp/core/memory_diagnostics.hpp"
#include "svp/exec/blake3_digest.hpp"
#include "svp/exec/cancellation_token.hpp"
#include "svp/exec/clock.hpp"
#include "svp/exec/in_process_executor.hpp"
#include "svp/exec/journal_error.hpp"
#include "svp/exec/journal_result_commit_sink.hpp"
#include "svp/exec/scheduler.hpp"
#include "svp/exec/source_fingerprint.hpp"
#include "svp/exec/task_type_restricted_executor.hpp"
#include "svp/media/media_ingest_plan.hpp"
#include "svp/models/cache.hpp"
#include "svp/models/runtime.hpp"
#include "svp/vision/noise_suppression.hpp"
#include "svp/vision/tasks/ocr_frame_batch_parameters.hpp"
#include "svp/vision/tasks/ocr_frame_batch_task.hpp"
#include "svp/vision/tasks/track_window_parameters.hpp"
#include "svp/vision/tasks/track_window_spec.hpp"
#include "svp/vision/tasks/track_window_task.hpp"

#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#if defined(__APPLE__)
#include <unistd.h>
#endif

namespace svp::builder {

namespace {

// The source every build reads, as the journal's source_fingerprint names it.
constexpr const char* kPrimarySourceId = "source_000";

// The journal's source fingerprint, hashed as the source_fingerprint stage
// (source_fingerprint_progress.hpp). A build may run from a probe JSON whose
// source file is absent. The color stage, and so a package build, fails
// without the file; a build stopped after another stage completes only if that
// stage can do without it. Such a source is fingerprinted as zero bytes, with
// no stage, so a resume still refuses a journal once the file appears or
// changes.
svp::exec::SourceFingerprintRecord fingerprint_build_source(
    const std::filesystem::path& source_path, BuildProgressSink& sink,
    const svp::exec::CancellationToken& cancellation) {
  std::error_code error;
  if (std::filesystem::is_regular_file(source_path, error)) {
    const std::uintmax_t size = std::filesystem::file_size(source_path, error);
    SourceFingerprintProgress progress(
        &sink, error ? 0 : static_cast<std::uint64_t>(size), &cancellation);
    progress.start();
    try {
      svp::exec::SourceFingerprintRecord record = svp::exec::fingerprint_source(
          kPrimarySourceId, source_path,
          [&progress](std::uint64_t bytes) { progress.hashed(bytes); });
      progress.complete();
      return record;
    } catch (const std::exception& failure) {
      progress.fail(failure.what());
      throw;
    }
  }
  return svp::exec::SourceFingerprintRecord{
      .source_id = kPrimarySourceId,
      .path = source_path.string(),
      .size_bytes = 0,
      .mtime_ns = std::nullopt,
      .blake3 = svp::exec::blake3_digest(std::string_view{})};
}

bool should_write_builder_foundation_json(
    const BuildPipelineOptions& options,
    const BuildStageExecutionPlan& stage_plan,
    const PackageSkeletonStageResult& package_result) {
  if (options.verbose) {
    return true;
  }
  if (!stage_plan.run_package_skeleton) {
    return true;
  }
  return package_result.json_output_path == options.output_path;
}

void remove_builder_foundation_json(
    const std::filesystem::path& json_output_path) {
  std::error_code ec;
  if (std::filesystem::is_regular_file(json_output_path, ec)) {
    std::filesystem::remove(json_output_path, ec);
  }
}

std::string join_task_ids(const std::vector<svp::exec::CommittedResult>& committed) {
  std::string ids;
  for (const svp::exec::CommittedResult& result : committed) {
    ids += (ids.empty() ? "" : ", ") + result.result.task_id;
  }
  return ids;
}

// Restores what an interrupted build already committed: each stage task's
// staging capture, in graph order, and its states for the tasks still to run;
// each frame-batch task's output for the OCR reducer.
void restore_committed_tasks(const std::vector<engine::PlannedStageTask>& tasks,
                             const svp::exec::TaskGraph& graph,
                             const std::vector<svp::exec::CommittedResult>& committed,
                             const std::filesystem::path& staging_dir,
                             engine::CommittedStageResults& results) {
  std::map<std::string, const engine::PlannedStageTask*> by_id;
  for (const engine::PlannedStageTask& task : tasks) {
    by_id.emplace(std::string(engine::stage_task_id(task.kind)), &task);
  }
  for (const svp::exec::CommittedResult& result : committed) {
    const auto stage = by_id.find(result.result.task_id);
    if (stage == by_id.end()) {
      const svp::exec::TaskSpec& spec = graph.node(graph.find(result.result.task_id).value()).spec;
      engine::record_committed_result(results, spec, result);
      continue;
    }
    const engine::StageTaskProducts products =
        engine::decode_stage_products(result.result.outputs, result.payloads);
    engine::restore_staging_scope(staging_dir, stage->second->scope, products.staging);
    results.record(result.result.task_id, products);
  }
}

// The OCR stage's batches: the partition a resumed build's journal recorded,
// else one cut by `batch_policy`.
engine::OcrFrameBatchPlan plan_ocr_batches(engine::OcrWorkPlan work,
                                           const svp::vision::OcrBatchPolicy& batch_policy,
                                           const BuildPipelineOptions& options,
                                           const std::vector<engine::PlannedStageTask>& tasks,
                                           const std::string& build_session_id,
                                           const engine::BuildJournalSession& journal_session) {
  const std::vector<std::string> depends_on = engine::ocr_stage_dependencies(tasks);
  if (options.journal_mode == RecoveryJournalMode::resume) {
    if (std::optional<std::vector<svp::vision::OcrSampleBatch>> recorded =
            engine::ocr_batches_from_task_ids(journal_session.recorded_task_ids(),
                                              work.samples.samples.size())) {
      return engine::make_ocr_frame_batch_plan_from_batches(
          std::move(work), std::move(*recorded), batch_policy, build_session_id, depends_on);
    }
  }
  return engine::make_ocr_frame_batch_plan(std::move(work), batch_policy, build_session_id,
                                           depends_on);
}

// The stages that run as subtasks: the OCR stage's frame batches
// (ocr_frame_batch_plan.hpp) and, in a --distributed build or when resuming
// a journal that recorded them, the tracking stage's windows
// (tracking_window_plan.hpp). A --distributed build with OCR work prepares
// its workers here, before any task runs, and sizes OCR batches and window
// leases from this Mac's measured costs. A resumed build keeps the OCR
// partition its journal recorded (tracking windows are the plan's own).
struct PlannedSplitExecution {
  std::shared_future<void> supply;
  std::optional<engine::OcrFrameBatchPlan> batches;
  std::size_t coordinator_slots = engine::kLocalOnlyOcrBatchSlots;
  std::vector<svp::exec::Executor*> workers;
  // Frees the workers' OCR sessions once every batch has committed.
  std::function<void()> release_ocr_workers;
  // --distributed only: the vision stage work this build dispatches (M4) and
  // the models its workers were given.
  std::map<std::string, DispatchedTypeCapacity, std::less<>> dispatched_capacity;
  std::shared_ptr<DispatchedWorkerExecutors> dispatched_workers;
  std::vector<svp::exec::TaskModelRef> dispatched_model_refs;
  // --distributed only: measures a dispatched type on this Mac in its stage
  // (DistributedFleet::measure_in_stage).
  std::function<std::optional<DispatchedTypeCapacity>(std::string_view)> measure_in_stage;
  std::optional<engine::TrackingWindowPlan> windows;
  std::size_t coordinator_tracking_slots = engine::kCoordinatorTrackWindowSlotsWithoutMeasurement;
  std::vector<svp::exec::Executor*> tracking_workers;
  // --distributed only: where this Mac's own slots report what they run
  // (DistributedFleet::local_load).
  std::shared_ptr<LocalTaskLoad> local_load;
  // --distributed only: the memory record all of this Mac's task slots share
  // (DistributedFleet::free_memory_for_slots).
  std::shared_ptr<engine::LocalSlotMemory> slot_memory;
};

DistributedTrackingWork distributed_tracking_work(const engine::TrackingWorkPlan& tracking) {
  std::size_t largest_window = 0;
  for (const svp::vision::VisualEntitySamplingWindow& window : tracking.plan.windows) {
    largest_window = std::max(largest_window, window.timestamps_us.size());
  }
  std::uint64_t peak_rss_mb = 0;
  if (svp::vision::visual_tracking_enabled(tracking.options.quality)) {
    peak_rss_mb += svp::vision::tasks::track_window_estimated_peak_rss_mb(
        largest_window, tracking.frame_width, tracking.frame_height,
        tracking.options.detector.maximum_detections,
        tracking.options.embedding_threads.intra_op);
  }
  if (tracking.plan.faces) {
    peak_rss_mb += svp::vision::tasks::track_window_faces_estimated_peak_rss_mb(
        tracking.plan.faces->face_frame);
  }
  return DistributedTrackingWork{.model_refs = tracking.model_refs,
                                 .options = tracking.options,
                                 .window_peak_rss_mb = peak_rss_mb};
}

PlannedSplitExecution plan_split_execution(
    const BuildPipelineOptions& options, const BuildStageExecutionPlan& stage_plan,
    const svp::media::MediaIngestPlan& plan, const nlohmann::json& plan_json,
    const svp::models::ThreadPlan& thread_plan, bool model_runtime_available,
    const svp::exec::SourceFingerprintRecord& source,
    const std::vector<engine::PlannedStageTask>& tasks, const std::string& build_session_id,
    const engine::BuildJournalSession& journal_session,
    const svp::vision::FrameCatalog& planned_catalog,
    const svp::exec::CancellationToken& cancellation, ProgressStageScope& preparation) {
  PlannedSplitExecution execution;
  std::optional<engine::OcrWorkPlan> work = engine::plan_ocr_work({
      .options = options,
      .stage_plan = stage_plan,
      .media_plan = plan,
      .media_plan_json = plan_json,
      .thread_plan = thread_plan,
      .model_runtime_available = model_runtime_available,
      .source_blake3 = source.blake3,
      .source_bytes = source.size_bytes,
  });
  std::optional<engine::TrackingWorkPlan> tracking;
  if (engine::split_tracking_stage(options.journal_mode, options.distributed != nullptr,
                                   journal_session.recorded_task_ids())) {
    tracking = engine::plan_tracking_work({
        .options = options,
        .stage_plan = stage_plan,
        .media_plan = plan,
        .media_plan_json = plan_json,
        .thread_plan = thread_plan,
        .model_runtime_available = model_runtime_available,
        .source_blake3 = source.blake3,
        .source_bytes = source.size_bytes,
    });
  }
  svp::vision::tasks::TrackWindowCostPolicy window_cost;
  // Workers are prepared with the OCR work (which carries what every task
  // shares). A build whose OCR does not split runs its tracking windows on
  // this Mac alone.
  if (work && options.distributed) {
    svp::vision::OcrBatchPolicy batch_policy;
    const DistributedVisionWork vision =
        engine::plan_distributed_vision_work(options.model_cache_dir, thread_plan);
    const DistributedAudioWork audio =
        engine::plan_distributed_audio_work(options, stage_plan, plan, thread_plan);
    const DistributedFleet fleet = options.distributed->prepare(DistributedOcrWork{
        .build_session_id = build_session_id,
        .source = work->source,
        .source_path = work->source_path,
        .model_refs = work->model_refs,
        .pp_ocr = work->pp_ocr,
        .model_cache_root = options.model_cache_dir,
        .ffmpeg_path = options.ffmpeg_path,
        .ffmpeg_build = work->ffmpeg_build,
        .thread_plan = thread_plan,
        .cancellation = &cancellation,
        .vision = vision,
        .tracking = tracking ? std::optional(distributed_tracking_work(*tracking))
                             : std::nullopt,
        .audio = audio,
        .progress_sink = options.progress_sink,
        .participation = options.participation,
        .preparation = &preparation,
    });
    execution.supply = fleet.supply;
    execution.workers = fleet.workers;
    execution.release_ocr_workers = fleet.release_ocr_workers;
    execution.coordinator_slots = std::max<std::size_t>(1, fleet.coordinator_ocr_slots);
    if (fleet.seconds_per_sample) {
      batch_policy.estimated_seconds_per_sample = *fleet.seconds_per_sample;
    }
    execution.dispatched_capacity = fleet.dispatched_capacity;
    execution.dispatched_workers = fleet.dispatched_workers;
    execution.dispatched_model_refs = work->model_refs;
    for (const std::optional<DistributedOnnxWork>* onnx :
         {&vision.text_embeddings, &vision.keyframe_embeddings, &vision.depth}) {
      if (*onnx) {
        execution.dispatched_model_refs.push_back((*onnx)->model_ref);
      }
    }
    for (const svp::exec::TaskModelRef& ref : audio.asr_model_refs) {
      execution.dispatched_model_refs.push_back(ref);
    }
    if (audio.diarization_model_ref) {
      execution.dispatched_model_refs.push_back(*audio.diarization_model_ref);
    }
    execution.measure_in_stage = fleet.measure_in_stage;
    execution.local_load = fleet.local_load;
    if (fleet.free_memory_for_slots) {
      execution.slot_memory =
          std::make_shared<engine::LocalSlotMemory>(fleet.free_memory_for_slots);
    }
    execution.tracking_workers = fleet.tracking_workers;
    execution.coordinator_tracking_slots =
        std::max<std::size_t>(1, fleet.coordinator_tracking_slots);
    if (fleet.seconds_per_tracking_frame) {
      window_cost.estimated_seconds_per_frame = *fleet.seconds_per_tracking_frame;
    }
    execution.batches = plan_ocr_batches(std::move(*work), batch_policy, options, tasks,
                                         build_session_id, journal_session);
  } else if (work) {
    execution.batches = plan_ocr_batches(std::move(*work), {}, options, tasks, build_session_id,
                                         journal_session);
  }
  if (tracking) {
    // Journals created before windows could start independently recorded the
    // old dependencies on every window. Keep that graph when resuming one.
    const bool stage_ordered =
        options.serial_pipeline ||
        !journal_session.recorded_task_dependencies(
             svp::vision::tasks::track_window_task_id(0)).empty();
    execution.windows = engine::make_tracking_window_plan(
        std::move(*tracking), window_cost, build_session_id, planned_catalog,
        stage_ordered ? engine::TrackingWindowSchedule::stage_ordered
                      : engine::TrackingWindowSchedule::independent,
        tasks);
  }
  return execution;
}

void report_resume(const engine::StartedJournal& started, std::size_t task_count,
                   const std::filesystem::path& journal_root, bool quiet) {
  if (quiet || !started.resume_report) {
    return;
  }
  std::cerr << "svp-builder: resuming from " << journal_root.string() << ": "
            << started.committed.size() << " of " << task_count
            << " tasks restored from the journal";
  if (!started.committed.empty()) {
    std::cerr << " (" << join_task_ids(started.committed) << ")";
  }
  std::cerr << "\n";
  std::string dependents;
  for (const svp::exec::DemotedTask& demoted : started.resume_report->demoted) {
    if (demoted.reason == svp::exec::DemotionReason::dependency_demoted) {
      dependents += (dependents.empty() ? "" : ", ") + demoted.task_id;
      continue;
    }
    std::cerr << "svp-builder: task " << demoted.task_id
              << " will run again: its journaled output failed verification ("
              << svp::exec::demotion_reason_name(demoted.reason) << ")\n";
  }
  if (!dependents.empty()) {
    std::cerr << "svp-builder: the stages that come after it will run again too: " << dependents
              << "\n";
  }
}

}  // namespace

BuildPipelineResult BuildPipeline::run(const BuildPipelineOptions& options) const {
  std::shared_ptr<BuildProgressSink> sink = options.progress_sink;
  if (!sink) {
    sink = default_progress_sink();
  }
  const auto& participation = options.participation;
  std::optional<svp::models::ThreadPlanResolution> resolved_thread_plan;
  const auto with_plan = [&resolved_thread_plan](BuildPipelineResult result) {
    result.thread_plan = resolved_thread_plan;
    return result;
  };
  // Ctrl-C / SIGTERM cancel this build from here on (build_interrupt.hpp).
  svp::exec::CancellationToken cancellation;
  const BuildInterruptScope interrupt_scope(cancellation);
  const auto cancelled_result = [&with_plan]() {
    return with_plan({.exit_code = cancelled_build_exit_code(),
                      .failure = BuildPipelineFailure::cancelled,
                      .error_message = "build interrupted"});
  };

  try {
    std::ostringstream diag_name;
    diag_name << "svp-builder-memory";
#if defined(__APPLE__)
    diag_name << "-" << static_cast<long long>(getpid());
#endif
    diag_name << ".jsonl";
    svp::core::configure_memory_diagnostics_from_environment(
        std::filesystem::current_path() / "build" / "diagnostics" /
        diag_name.str());
    svp::core::check_memory_limit("builder.run.start", {
        {"source", options.source_path},
        {"output", options.output_path.string()},
        {"staging_dir", options.staging_dir.string()}
    });

    BuildPipelineOptions effective_options = options;
    if (effective_options.model_cache_dir.empty()) {
      effective_options.model_cache_dir = svp::models::model_cache_root();
    }

    const std::string stop_after_name(build_stage_name(effective_options.stop_after));
    const BuildStageExecutionPlan stage_plan =
        execution_plan_for_stage(effective_options.stop_after);

    if (schedules_model_backed_work(stage_plan)) {
      ProgressStageScope preflight(sink.get(), ProgressStageId::model_cache_preflight);
      preflight.open();
      try {
        verify_authoritative_model_cache(effective_options.model_cache_dir);
        preflight.complete();
      } catch (const std::exception& error) {
        preflight.fail(error.what());
        throw;
      }
    }

    // Every runtime thread count for this build is fixed here, once, and
    // passed to each stage. Memory diagnostics must be configured first: they
    // gate the recognition-worker override.
    resolved_thread_plan = resolve_build_thread_plan(
        effective_options, svp::models::detect_host_cpu_topology(),
        svp::models::process_environment_lookup(),
        svp::core::memory_diagnostics_enabled());
    const svp::models::ThreadPlan& thread_plan = resolved_thread_plan->plan;

    sink->emit(make_stage_started(ProgressStageId::media_probe));
    svp::media::MediaProbe probe = load_or_run_probe(
        options.source_path, options.probe_json_path, options.ffprobe_path);
    if (stage_plan.run_audio) {
      resolve_source_audio_decoders(probe, options, *sink);
    }
    const svp::media::MediaIngestPlan plan =
        svp::media::build_media_ingest_plan(options.source_path, std::move(probe));
    const nlohmann::json plan_json = svp::media::media_ingest_plan_to_json(plan);
    sink->emit(make_stage_completed(ProgressStageId::media_probe));

    const bool user_supplied_staging = !effective_options.staging_dir.empty();
    const std::filesystem::path staging_dir =
        user_supplied_staging
            ? effective_options.staging_dir
            : default_staging_dir_for_output(effective_options.output_path);
    // A resumed build rebuilds staging from the journal alone, so whatever an
    // interrupted run left in a reused staging directory is cleared first.
    if (effective_options.reset_staging_before_stages ||
        (user_supplied_staging &&
         effective_options.journal_mode == RecoveryJournalMode::resume)) {
      std::filesystem::remove_all(staging_dir);
    }
    std::filesystem::create_directories(staging_dir);
    StagingCleanupGuard staging_guard(staging_dir, user_supplied_staging);
    const bool model_runtime_available = svp::models::OnnxSession::is_available();
    svp::models::set_onnx_verbose(options.verbose);
    svp::audio::set_whisper_verbose(options.verbose);
    svp::vision::set_opencv_verbose(options.verbose);

    if (!effective_options.sherpa_lib_path.empty()) {
      svp::audio::set_sherpa_lib_path(effective_options.sherpa_lib_path);
    }

    // Frame IDs come from the plan, not from which stage decodes first.
    svp::vision::FrameCatalog planned_catalog;
    plan_build_frames(planned_catalog, stage_plan, plan,
                      effective_options.visual_tracking_quality,
                      effective_options.capability_switches.face_capture,
                      model_runtime_available);

    // Plan the build as whole-stage tasks.
    const BuilderConcurrencyPolicy policy =
        builder_concurrency_policy(effective_options.performance, 1);
    const std::vector<engine::PlannedStageTask> tasks = engine::plan_stage_tasks({
        .stage_plan = stage_plan,
        .serial_pipeline = effective_options.serial_pipeline,
        .single_video_heavy_lanes = policy.single_video_heavy_lanes,
        .microphone_stream_mode =
            stage_plan.run_audio &&
            audio_uses_microphone_path(effective_options, plan, model_runtime_available),
        .svpi_publication = stage_plan.run_package_skeleton && effective_options.svpi.has_value(),
    });
    const svp::exec::SourceFingerprintRecord source =
        fingerprint_build_source(std::filesystem::path(options.source_path), *sink, cancellation);
    ProgressStageScope preparation(sink.get(), ProgressStageId::worker_preparation, &cancellation);
    if (effective_options.distributed) {
      preparation.open();
    }
    const std::string build_inputs = engine::build_inputs_blake3(
        engine::describe_build_inputs(effective_options, source, plan_json, thread_plan));

    engine::BuildJournalSession journal_session(
        effective_options.journal_mode,
        effective_options.journal_output_path.empty() ? effective_options.output_path
                                                      : effective_options.journal_output_path);
    const std::string build_session_id = journal_session.prepare();
    PlannedSplitExecution ocr_execution = plan_split_execution(
        effective_options, stage_plan, plan, plan_json, thread_plan, model_runtime_available,
        source, tasks, build_session_id, journal_session, planned_catalog, cancellation, preparation);
    // If no fleet was needed, planning alone completes the stage.
    preparation.complete();
    const engine::OcrFrameBatchPlan* ocr_batches =
        ocr_execution.batches ? &*ocr_execution.batches : nullptr;
    const engine::TrackingWindowPlan* tracking_windows =
        ocr_execution.windows ? &*ocr_execution.windows : nullptr;
    const svp::exec::TaskGraph graph = engine::make_split_build_task_graph(
        tasks, build_session_id, build_inputs,
        engine::SplitStageTasks{.ocr_batches = ocr_batches,
                                .tracking_windows = tracking_windows});
    std::optional<engine::StartedJournal> started_journal;
    try {
      started_journal.emplace(journal_session.start(graph, source));
    } catch (const svp::exec::JournalError& error) {
      if (error.code() != svp::exec::JournalErrorCode::io_error ||
          effective_options.journal_mode == RecoveryJournalMode::resume) {
        throw;
      }
      // The journal lives beside the output; if it cannot be created there,
      // neither can the output.
      const std::string message =
          "failed to write SVP package: " +
          resolve_package_skeleton_output_paths(effective_options.output_path)
              .package_path.string() +
          " (cannot create its recovery journal: " + error.what() + ")";
      std::cerr << "svp-builder: " << message << "\n";
      return with_plan({.exit_code = kBuildFailedExitCode,
                        .failure = BuildPipelineFailure::package_write,
                        .error_message = message});
    }
    engine::StartedJournal& started = *started_journal;
    if (cancellation.requested()) {
      started.journal.set_build_session_status(build_session_id,
                                               svp::exec::BuildSessionStatus::interrupted);
      return cancelled_result();
    }

    engine::CommittedStageResults results;
    restore_committed_tasks(tasks, graph, started.committed, staging_dir, results);
    report_resume(started, graph.size(), journal_session.journal_root(),
                  effective_options.quiet);
    std::set<std::string> resumed_ids;
    for (const svp::exec::CommittedResult& committed : started.committed) {
      resumed_ids.insert(committed.result.task_id);
    }
    const svp::exec::SteadyClock clock;
    std::optional<engine::TrackingWindowProgress> tracking_progress;
    if (tracking_windows != nullptr) {
      tracking_progress.emplace(*tracking_windows, *sink, clock, effective_options.quiet,
                                resumed_ids);
    }

    svp::exec::TaskTypeRegistry registry;
    engine::StageOutputAccess outputs;
    engine::StageExitRecord stage_exits;
    const auto pp_ocr_sessions = std::make_shared<svp::vision::tasks::PpOcrSessionPool>();
    // --distributed: the vision stages hand their per-item work to tasks on
    // this Mac's measured slots and the workers (M4, vision_dispatch_setup
    // .hpp). Other builds have no dispatch, and their stages run as always.
    std::unique_ptr<engine::BuildVisionDispatch> vision_dispatch;
    if (ocr_batches != nullptr && !ocr_execution.dispatched_capacity.empty()) {
      vision_dispatch = engine::make_build_vision_dispatch({
          .source_path = ocr_batches->work.source_path,
          .registry = registry,
          .model_cache_root = effective_options.model_cache_dir,
          .ffmpeg_path = effective_options.ffmpeg_path,
          .pp_ocr_sessions = pp_ocr_sessions,
          .setup = {.build_session_id = build_session_id,
                    .source = ocr_batches->work.source,
                    .source_width = plan.primary_video_stream.width,
                    .source_height = plan.primary_video_stream.height,
                    .ffmpeg_build = ocr_batches->work.ffmpeg_build,
                    .model_refs = ocr_execution.dispatched_model_refs,
                    .capacity = ocr_execution.dispatched_capacity,
                    .workers = ocr_execution.dispatched_workers,
                    .cancellation = &cancellation,
                    .report = !effective_options.quiet,
                    .release_idle_models = {},
                    .local_load = ocr_execution.local_load,
                    .slot_memory = ocr_execution.slot_memory,
                    .participation = participation}});
    }
    // --distributed: the audio transcription stage hands its ASR chunks and
    // diarization windows to tasks on this Mac's measured slots and the
    // workers (M5, audio_work_dispatch.hpp).
    std::unique_ptr<engine::BuildAudioDispatch> audio_dispatch;
    if (ocr_batches != nullptr && ocr_execution.dispatched_workers &&
        (ocr_execution.dispatched_capacity.contains(
             svp::audio::tasks::kAsrChunkBatchTaskType) ||
         ocr_execution.measure_in_stage)) {
      audio_dispatch = engine::make_build_audio_dispatch({
          .registry = registry,
          .model_cache_root = effective_options.model_cache_dir,
          .setup = {.build_session_id = build_session_id,
                    .source = ocr_batches->work.source,
                    .ffmpeg_build = ocr_batches->work.ffmpeg_build,
                    .model_refs = ocr_execution.dispatched_model_refs,
                    .capacity = ocr_execution.dispatched_capacity,
                    .workers = ocr_execution.dispatched_workers,
                    .cancellation = &cancellation,
                    .report = !effective_options.quiet,
                    .release_idle_models = {},
                    .local_load = ocr_execution.local_load,
                    .slot_memory = ocr_execution.slot_memory,
                    .participation = participation},
          .extras = {.measure_in_stage = ocr_execution.measure_in_stage}});
    }
    // What the worker supply threw, when that is why the build failed. A write
    // stage that waits for the supply runs alone, after every other stage has
    // committed, so no other failure can precede it.
    std::exception_ptr supply_failure;
    PackageDraft package_draft(journal_session.journal_root());
    const engine::StageTaskEnvironment environment{
        .options = effective_options,
        .stage_plan = stage_plan,
        .plan = plan,
        .plan_json = plan_json,
        .staging_dir = staging_dir,
        .thread_plan = thread_plan,
        .model_runtime_available = model_runtime_available,
        .planned_catalog = planned_catalog,
        .progress_sink = *sink,
        .results = results,
        .package_draft = package_draft,
        .ocr_batches = ocr_batches,
        .pp_ocr_sessions = pp_ocr_sessions,
        .vision_dispatch = vision_dispatch ? &vision_dispatch->dispatch : nullptr,
        .audio_dispatch = audio_dispatch ? &audio_dispatch->dispatch : nullptr,
        .tracking_windows = tracking_windows,
        .track_window_runtimes = std::make_shared<svp::vision::tasks::TrackWindowRuntimePool>(),
        .tracking_progress = tracking_progress ? &*tracking_progress : nullptr,
        .await_worker_supply = [&] {
          if (ocr_execution.supply.valid()) {
            try {
              ocr_execution.supply.get();
            } catch (...) {
              supply_failure = std::current_exception();
              throw;
            }
          }
          svp::exec::throw_if_cancelled(cancellation, "package publication");
        }};
    engine::register_stage_task_types(registry, tasks, environment, outputs, stage_exits);
    if (ocr_batches != nullptr) {
      outputs.register_input(ocr_batches->work.source, ocr_batches->work.source_path);
      svp::vision::tasks::register_ocr_frame_batch_task(
          registry,
          svp::vision::tasks::OcrFrameBatchWorkerEnvironment{
              .model_cache_root = effective_options.model_cache_dir,
              .ffmpeg_path = effective_options.ffmpeg_path,
              .write_output =
                  [&outputs](std::span<const std::byte> bytes, std::string media_type,
                             std::string role) {
                    return outputs.put(bytes, std::move(media_type), std::move(role));
                  },
              .model_cache_for = {},
              .record_start_failures = true},
          environment.pp_ocr_sessions);
    }
    if (tracking_windows != nullptr) {
      outputs.register_input(tracking_windows->work.source, tracking_windows->work.source_path);
      svp::vision::tasks::register_track_window_task(
          registry,
          svp::vision::tasks::TrackWindowWorkerEnvironment{
              .model_cache_root = effective_options.model_cache_dir,
              .ffmpeg_path = effective_options.ffmpeg_path,
              .write_output =
                  [&outputs](std::span<const std::byte> bytes, std::string media_type,
                             std::string role) {
                    return outputs.put(bytes, std::move(media_type), std::move(role));
                  },
              .model_cache_for = {},
              .record_start_failures = true},
          environment.track_window_runtimes);
    }

    // One slot per stage task that can run at once: the graph's edges encode
    // the concurrency policy, so they alone bound concurrency. Frame batches
    // and tracking windows have executors of their own: this Mac's slots for
    // each and, when distributed, the workers'.
    svp::exec::InProcessExecutor executor(
        registry, outputs,
        svp::exec::InProcessExecutorOptions{
            .executor_id = "in-process",
            .threads = engine::stage_task_graph_width(tasks),
            .worker_session_id = "ws_" + build_session_id,
            .runtime_id = {}});
    const std::set<std::string, std::less<>> frame_batch_types{
        std::string(svp::vision::tasks::kOcrFrameBatchTaskType)};
    const std::set<std::string, std::less<>> window_types{
        std::string(svp::vision::tasks::kTrackWindowTaskType)};
    const std::set<std::string, std::less<>> subtask_types{
        std::string(svp::vision::tasks::kOcrFrameBatchTaskType),
        std::string(svp::vision::tasks::kTrackWindowTaskType)};
    svp::exec::TaskTypeExcludingExecutor stages_only(executor, subtask_types);
    std::optional<svp::exec::InProcessExecutor> ocr_executor;
    std::optional<svp::exec::TaskTypeRestrictedExecutor> ocr_only;
    std::optional<engine::MemoryAdmittingExecutor> ocr_admitted;
    std::optional<engine::LoadReportingExecutor> ocr_reported;
    std::vector<svp::exec::Executor*> executors{&stages_only};
    if (ocr_batches != nullptr) {
      ocr_executor.emplace(registry, outputs,
                           svp::exec::InProcessExecutorOptions{
                               .executor_id = "in-process-ocr",
                               .threads = ocr_execution.coordinator_slots,
                               .worker_session_id = "ws_" + build_session_id + "_ocr",
                               .runtime_id = {}});
      ocr_only.emplace(*ocr_executor, frame_batch_types);
      executors.push_back(&*ocr_only);
      if (ocr_execution.slot_memory) {
        // Every batch has the estimate its slots were sized for.
        ocr_admitted.emplace(*ocr_only, ocr_execution.slot_memory, std::nullopt);
        executors.back() = &*ocr_admitted;
      }
      if (ocr_execution.local_load) {
        ocr_reported.emplace(*executors.back(), ocr_execution.local_load);
        executors.back() = &*ocr_reported;
      }
      executors.insert(executors.end(), ocr_execution.workers.begin(),
                       ocr_execution.workers.end());
    }
    std::optional<svp::exec::InProcessExecutor> window_executor;
    std::optional<svp::exec::TaskTypeRestrictedExecutor> windows_only;
    std::optional<engine::MemoryAdmittingExecutor> windows_admitted;
    std::optional<engine::LoadReportingExecutor> windows_reported;
    if (tracking_windows != nullptr) {
      window_executor.emplace(registry, outputs,
                              svp::exec::InProcessExecutorOptions{
                                  .executor_id = "in-process-tracking",
                                  .threads = ocr_execution.coordinator_tracking_slots,
                                  .worker_session_id = "ws_" + build_session_id + "_tracking",
                                  .runtime_id = {},
                                  // In-process slots are sized before the build,
                                  // and their leases are checked against memory
                                  // only while an oversized task runs here
                                  // (local_slot_memory.hpp). Keep the
                                  // coordinator's existing vision lane budget.
                                  .available = [&results, deps = engine::tracking_stage_dependencies(tasks)] {
                                    return std::all_of(deps.begin(), deps.end(),
                                                       [&results](const auto& id) {
                                                         return results.contains(id);
                                                       });
                                  }});
      windows_only.emplace(*window_executor, window_types);
      executors.push_back(&*windows_only);
      if (ocr_execution.slot_memory) {
        // The slots were sized for the build's largest window.
        windows_admitted.emplace(*windows_only, ocr_execution.slot_memory, std::nullopt);
        executors.back() = &*windows_admitted;
      }
      if (ocr_execution.local_load) {
        windows_reported.emplace(*executors.back(), ocr_execution.local_load);
        executors.back() = &*windows_reported;
      }
      executors.insert(executors.end(), ocr_execution.tracking_workers.begin(),
                       ocr_execution.tracking_workers.end());
    }
    svp::exec::JournalResultCommitSink journal_sink(started.journal);
    engine::StageResultCommitSink commit_sink(journal_sink, results);
    svp::exec::SchedulerPolicy scheduler_policy = engine::whole_stage_scheduler_policy();
    scheduler_policy.task_types.emplace(std::string(svp::vision::tasks::kOcrFrameBatchTaskType),
                                        engine::ocr_frame_batch_task_policy());
    scheduler_policy.task_types.emplace(
        std::string(svp::vision::tasks::kTrackWindowTaskType),
        engine::track_window_task_policy(ocr_execution.tracking_workers.size()));
    std::optional<engine::OcrBatchObserver> ocr_observer;
    if (ocr_batches != nullptr) {
      // Once every batch has committed, the workers' OCR sessions only hold
      // memory (their PP-OCR models) while later stages, such as tracking
      // windows, run there.
      ocr_observer.emplace(*ocr_batches, *sink, clock, effective_options.quiet, resumed_ids,
                           ocr_execution.release_ocr_workers);
    }
    BuildParticipation::SchedulerId scheduler_id{};
    if (participation) {
      scheduler_id = participation->new_scheduler();
      for (const svp::exec::Executor* scheduled : executors) {
        participation->scheduler_executor(scheduler_id, scheduled->id());
      }
    }
    svp::exec::AttemptObserver observer;
    if (ocr_observer || tracking_progress || participation) {
      observer = [&ocr_observer, &tracking_progress, &participation,
                  &graph, scheduler_id](const svp::exec::AttemptEvent& event) {
        if (ocr_observer) ocr_observer->observe(event);
        if (tracking_progress) tracking_progress->observe(event);
        if (participation) {
          const std::optional<std::size_t> node = graph.find(event.task_id);
          participation->observe(scheduler_id, event,
                                 node ? std::string_view(graph.node(*node).spec.task_type)
                                      : std::string_view());
        }
      };
    }
    const svp::exec::BuildOutcome outcome =
        svp::exec::Scheduler(scheduler_policy, clock)
            .run(graph, executors, commit_sink, cancellation, observer, started.committed);
    bool cancelled =
        outcome.status == svp::exec::BuildStatus::cancelled || cancellation.requested();
    if (ocr_execution.supply.valid()) {
      if (outcome.status == svp::exec::BuildStatus::succeeded && !cancelled) {
        // Also covers stop-after and resumed builds without a publication lease.
        try {
          ocr_execution.supply.get();
          cancelled = cancellation.requested();
        } catch (...) {
          supply_failure = std::current_exception();
        }
      } else {
        // The build is already over: stop its pending copies the way Ctrl-C
        // does, and report why it ended, not what stopping them did.
        cancellation.request();
        ocr_execution.supply.wait();
      }
    }
    if (ocr_observer && effective_options.distributed && !effective_options.quiet) {
      std::cerr << ocr_observer->summary();
    }
    if (tracking_progress && !effective_options.quiet) {
      std::cerr << tracking_progress->summary();
    }

    if (cancelled) {
      started.journal.set_build_session_status(build_session_id,
                                               svp::exec::BuildSessionStatus::interrupted);
      started.journal.close();
      return cancelled_result();
    }
    if (supply_failure || outcome.status == svp::exec::BuildStatus::failed) {
      // Why the build failed is what it reports, even when the journal cannot
      // record that it did.
      try {
        started.journal.set_build_session_status(build_session_id,
                                                 svp::exec::BuildSessionStatus::failed);
        started.journal.close();
      } catch (const std::exception& error) {
        std::cerr << "svp-builder: warning: cannot mark the recovery journal failed: "
                  << error.what() << "\n";
      }
      if (supply_failure) {
        // In its own words, not as the failure of the task that waited for it.
        std::rethrow_exception(supply_failure);
      }
      const std::string message =
          outcome.failure ? outcome.failure->message : std::string("build failed");
      if (const std::optional<int> exit_code = stage_exits.exit_code()) {
        // Say here, once every stage has ended, why one asked for an exit
        // status: what it printed while others ran may be lost, because they
        // silence stderr around noisy libraries (noise_suppression.hpp). An
        // SVPI build's caller reports the message (task and reason) itself.
        if (!effective_options.svpi) {
          std::cerr << "svp-builder: " << message << "\n";
        }
        return with_plan({.exit_code = *exit_code,
                          .failure = BuildPipelineFailure::processing,
                          .error_message = message});
      }
      svp::core::trace_memory_event("builder.run.exception", {{"error", message}});
      std::cerr << "svp-builder: " << message << "\n";
      return with_plan({.exit_code = kBuildFailedExitCode,
                        .failure = BuildPipelineFailure::processing,
                        .error_message = message});
    }

    if (const std::optional<std::string> problem =
            engine::published_output_problem(tasks, results, effective_options)) {
      throw engine::RecoveryJournalBlocked(
          "--resume: " + *problem + "; pass --fresh to rebuild it");
    }
    for (const std::string& problem :
         engine::unreproducible_staging_entries(staging_dir, tasks, results)) {
      std::cerr << "svp-builder: warning: the recovery journal would not reproduce "
                   "staging entry "
                << problem << "\n";
    }

    nlohmann::json output = engine::assemble_foundation_json(tasks, results);
    PackageSkeletonStageResult package_result;
    package_result.json_output_path = options.output_path;
    if (stage_plan.run_package_skeleton) {
      package_result = engine::committed_package_result(results, effective_options);
      // The package is this build's output unless it publishes an SVPI,
      // whose package is internal.
      if (package_result.package_written && !effective_options.svpi) {
        sink->emit(make_artifact_written(ProgressStageId::package_write,
                                         package_result.package_path));
      }
    }
    BuildPipelineContext context{effective_options, stage_plan, plan, staging_dir,
                                 thread_plan, model_runtime_available, output,
                                 planned_catalog, *sink};

    output["builder_command"] = {
        {"command", "build"},
        {"stop_after", stop_after_name},
        {"ocr_performance", effective_options.performance.ocr_performance_profile},
        {"visual_tracking_quality", effective_options.visual_tracking_quality},
        {"valid_svp_package_written", package_result.validator_passes},
        {"thread_plan",
         svp::models::thread_plan_resolution_to_json(*resolved_thread_plan)},
    };
    if (effective_options.runtime_tools) {
      output["builder_command"]["runtime_tools"] =
          runtime_tools_json(*effective_options.runtime_tools);
    }

    if (stage_plan.run_package_skeleton) {
      output["builder_command"]["package_path"] =
          package_result.package_path.string();
      output["builder_command"]["validator"] = {
          {"exit_code", package_result.validator_exit_code},
          {"validation_report_stored", package_result.validation_report_stored},
          {"validator_proven_valid", package_result.validator_passes},
          {"report", package_result.validation_report_json}};
      if (package_result.validation_report_stored) {
        output["builder_command"]["validator"]["validation_report_path"] =
            "provenance/validation.json";
      }
    }

    const bool write_foundation_json =
        should_write_builder_foundation_json(options, stage_plan, package_result);
    if (stage_plan.run_package_skeleton && package_result.publication_refused) {
      // A refused draft leaves the destination untouched, its foundation
      // JSON included: the failing report stays in the kept journal and in
      // staging (provenance/validation.json).
    } else if (write_foundation_json) {
      write_json_file(package_result.json_output_path, output);
      emit_artifact_written(context,
                            stage_plan.run_package_skeleton
                                ? ProgressStageId::package_write
                                : ProgressStageId::media_probe,
                            package_result.json_output_path,
                            "builder foundation JSON");
    } else {
      remove_builder_foundation_json(package_result.json_output_path);
    }

    if (options.verbose) {
      print_build_progress(context, package_result);
    }

    BuildPipelineResult finished;
    if (stage_plan.run_package_skeleton && effective_options.svpi) {
      finished.svpi = engine::svpi_publication_result(results);
    }

    // RC2 §20.5.1: the journal is deleted only after the published artifact
    // was finalized and passed strict validation.
    const std::optional<std::string> unpublished =
        engine::unfinished_publication(stage_plan, package_result, finished.svpi);
    std::string journal_note;
    if (!unpublished) {
      started.journal.finish_success(svp::exec::JournalRetention::delete_on_success);
    } else {
      started.journal.set_build_session_status(build_session_id,
                                               svp::exec::BuildSessionStatus::failed);
      started.journal.close();
      journal_note = engine::kept_journal_note(*unpublished, journal_session.journal_root());
      std::cerr << "svp-builder: " << journal_note << "\n";
    }
    if (stage_plan.run_package_skeleton && package_result.publication_refused) {
      // The draft failed validation: nothing was published, and the build
      // ends with the validator's exit code like a failed final validation.
      svp::core::check_memory_limit("builder.run.complete.draft_validator_failed");
      finished.exit_code = package_result.validator_exit_code;
      finished.error_message = journal_note;
      finished.validation_errors = package_validation_errors(package_result);
      return with_plan(std::move(finished));
    }
    if (stage_plan.run_package_skeleton && !package_result.package_written) {
      // A package that was never written is a failed build, whatever the
      // earlier stages reported; never let it fall through to success.
      const std::string message =
          "failed to write SVP package: " + package_result.package_path.string();
      std::cerr << "svp-builder: " << message << "\n";
      finished.exit_code = kBuildFailedExitCode;
      finished.failure = BuildPipelineFailure::package_write;
      finished.error_message = message + "; " + journal_note;
      return with_plan(std::move(finished));
    }
    if (stage_plan.run_package_skeleton && !package_result.validator_passes) {
      svp::core::check_memory_limit("builder.run.complete.validator_failed");
      finished.exit_code = package_result.validator_exit_code;
      finished.error_message = journal_note;
      finished.validation_errors = package_validation_errors(package_result);
      return with_plan(std::move(finished));
    }
    svp::core::check_memory_limit("builder.run.complete");
    finished.error_message = journal_note;
    staging_guard.cleanup_on_success();
    return with_plan(std::move(finished));
  } catch (const DistributedPreparationError& error) {
    std::cerr << "svp-builder: " << error.what() << "\n";
    return with_plan({.exit_code = kBuildFailedExitCode,
                      .failure = BuildPipelineFailure::processing,
                      .error_message = error.what()});
  } catch (const engine::RecoveryJournalBlocked& error) {
    std::cerr << "svp-builder: " << error.what() << "\n";
    return with_plan({.exit_code = kBuildFailedExitCode,
                      .failure = BuildPipelineFailure::recovery_journal,
                      .error_message = error.what()});
  } catch (const ModelCachePreflightError& error) {
    svp::core::trace_memory_event("builder.run.exception", {
        {"error", error.what()}
    });
    std::cerr << "svp-builder: " << error.what() << "\n";
    return with_plan({.exit_code = kBuildFailedExitCode,
            .failure = BuildPipelineFailure::model_cache_preflight,
            .error_message = error.what()});
  } catch (const std::exception& error) {
    svp::core::trace_memory_event("builder.run.exception", {
        {"error", error.what()}
    });
    std::cerr << "svp-builder: " << error.what() << "\n";
    return with_plan({.exit_code = kBuildFailedExitCode,
            .failure = BuildPipelineFailure::processing,
            .error_message = error.what()});
  }
}

}  // namespace svp::builder
