#include "svp/vision/visual_entity_window.hpp"

#include "measurement_cpu.hpp"
#include "outline_batch.hpp"
#include "outline_silence.hpp"
#include "tracking_measurement.hpp"

#include "svp/progress/measurement_log.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/visual_entity_frame_decoder.hpp"

#include <algorithm>
#include <chrono>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>

namespace svp::vision {
namespace {

VisualEntityDetectorDiagnostics diagnostics_since(
    const VisualEntityDetectorDiagnostics& before,
    const VisualEntityDetectorDiagnostics& after) {
  return {
      .queries_evaluated = after.queries_evaluated - before.queries_evaluated,
      .confidence_filtered = after.confidence_filtered - before.confidence_filtered,
      .area_filtered = after.area_filtered - before.area_filtered,
      .duplicate_filtered = after.duplicate_filtered - before.duplicate_filtered,
      .cap_filtered = after.cap_filtered - before.cap_filtered,
      .detections_emitted = after.detections_emitted - before.detections_emitted};
}

void apply_planned_identity(std::vector<ColorRasterFrame>& frames,
                            const VisualEntityWindowFrameIdentity& identity) {
  if (identity.frame_catalog != nullptr || identity.planned_frame_ids.empty()) {
    return;
  }
  if (frames.size() > identity.planned_frame_ids.size() ||
      frames.size() > identity.planned_frame_indices.size()) {
    throw std::invalid_argument(
        "visual entity window decoded more frames than it has planned IDs");
  }
  // Frames are read in timestamp order and stop at the first short read, so
  // decoded frame i is the window's timestamp i.
  for (std::size_t index = 0; index < frames.size(); ++index) {
    frames[index].frame_id = identity.planned_frame_ids[index];
    frames[index].frame_index = identity.planned_frame_indices[index];
  }
}

}  // namespace

VisualEntityPipelinePlan plan_visual_entity_pipeline(
    const media::MediaIngestPlan& media_plan,
    const VisualEntityPipelineOptions& options) {
  const VisualTrackingQuality quality = visual_entity_window_quality(options);
  const auto quality_policy = visual_tracking_quality_policy(quality);
  VisualEntityPipelinePlan plan;
  plan.sampling = visual_entity_sampling_options(quality_policy);
  plan.depth_schedule = options.depth_schedule;
  plan.depth_schedule.periodic_interval_us = quality_policy.depth_interval_us;
  if (plan.depth_schedule.periodic_interval_us < plan.sampling.sample_interval_us ||
      plan.depth_schedule.periodic_interval_us % plan.sampling.sample_interval_us != 0) {
    throw std::invalid_argument(
        "visual entity depth cadence must be an integer multiple of the RGB cadence");
  }
  plan.duration_us = compute_media_duration_us(media_plan);
  plan.windows = make_visual_entity_sampling_plan(plan.duration_us, plan.sampling);
  if (options.faces) {
    const auto source_display =
        face_capture::source_display_size(media_plan.canonical_raster.display);
    plan.faces = face_capture::FaceCaptureParameters{
        .tracker_quality = std::string(visual_tracking_quality_name(quality)),
        .sampling = face_capture::make_face_sampling_plan(plan.duration_us, plan.sampling),
        .source_display = source_display,
        .face_frame = face_capture::face_frame_size(source_display)};
    plan.face_raster = {media_plan.canonical_raster.width, media_plan.canonical_raster.height};
  }
  return plan;
}

VisualEntityDetectorOptions visual_entity_window_detector_options(
    const VisualEntityPipelineOptions& options) {
  VisualEntityDetectorOptions detector = options.detector;
  detector.execution_provider = options.execution_provider;
  return detector;
}

VisualEntityWindowRuntimes load_visual_entity_window_runtimes(
    const std::filesystem::path& model_cache_root,
    const VisualEntityPipelineOptions& options) {
  // Load order is the stage's: embedding, depth, detector.
  VisualEntityWindowRuntimes runtimes;
  if (options.faces) {
    runtimes.faces = face_capture::load_face_models(model_cache_root, options.faces->models);
  }
  runtimes.track_entities = visual_tracking_enabled(options.quality);
  if (!runtimes.track_entities) return runtimes;
  runtimes.embedding = load_visual_entity_embedding_runtime(
      model_cache_root, options.embedding_model_id, options.execution_provider,
      options.embedding_threads);
  runtimes.depth = load_depth_inference_runtime(
      model_cache_root, svp::models::kDepthAnythingV2SmallModelId,
      options.execution_provider, options.depth_threads);
  runtimes.detector = load_visual_entity_detector(
      model_cache_root, visual_entity_window_detector_options(options));
  return runtimes;
}

bool visual_entity_window_runtimes_complete(const VisualEntityWindowRuntimes& runtimes) {
  return !runtimes.track_entities ||
         (runtimes.detector.session != nullptr && runtimes.depth.session != nullptr &&
          runtimes.embedding.session != nullptr);
}

VisualEntityWindowRuntimeStatus visual_entity_window_runtime_status(
    const VisualEntityWindowRuntimes& runtimes) {
  return {.detector_loaded = runtimes.detector.session != nullptr,
          .detector_blocker = runtimes.detector.blocker,
          .detector_model_refs = runtimes.detector.model_refs,
          .detector_model_identity = runtimes.detector.model_identity,
          .depth_loaded = runtimes.depth.session != nullptr,
          .depth_blocker = runtimes.depth.blocker};
}

VisualEntityWindowRequest make_visual_entity_window_request(
    const media::MediaIngestPlan& media_plan,
    const std::filesystem::path& ffmpeg_path,
    const VisualEntityPipelineOptions& options,
    const VisualEntityPipelinePlan& plan,
    std::size_t window_index) {
  std::optional<face_capture::FaceWindowRequest> faces;
  if (plan.faces) {
    faces = face_capture::FaceWindowRequest{
        .source_display = plan.faces->source_display,
        .face_frame = plan.faces->face_frame,
        .stride = plan.faces->sampling.stride,
        .sample_count =
            face_capture::face_samples_of_window(plan.faces->sampling, window_index).size()};
  }
  return {.source_path = media_plan.source_path,
          .ffmpeg_path = ffmpeg_path,
          .frame_width = media_plan.canonical_raster.width,
          .frame_height = media_plan.canonical_raster.height,
          .window = plan.windows.at(window_index),
          .depth_schedule = plan.depth_schedule,
          .cut_detection = options.cut_detection,
          .embedding_model_id = options.embedding_model_id,
          .execution_provider = options.execution_provider,
          .embedding_threads = options.embedding_threads,
          .additional_proposals = {},
          .track_entities = visual_tracking_enabled(options.quality),
          .faces = std::move(faces)};
}

VisualEntityWindowOutcome run_visual_entity_window(
    const VisualEntityWindowRequest& request,
    VisualEntityWindowRuntimes& runtimes,
    const VisualEntityWindowFrameIdentity& identity,
    const VisualEntityWindowCheckpoint& checkpoint,
    std::string_view measurement_session,
    std::string_view measurement_task) {
  const auto check = [&checkpoint] {
    if (checkpoint) checkpoint();
  };
  using namespace tracking_measurement;
  visual_entity_internal::ActiveWindow active_window;
  const bool enabled = svp::progress::measurement_enabled();
  std::optional<Window> timing;
  std::optional<Context> context;
  if (enabled) context.emplace(timing.emplace());
  const auto started_wall = enabled ? svp::progress::measurement_wall_us() : 0;
  const auto started = enabled ? Clock::now() : Clock::time_point{};
  auto phase_started = started;
  auto process_cpu = enabled ? measurement::cpu(RUSAGE_SELF) : measurement::Cpu{};
  auto child_cpu = enabled ? measurement::cpu(RUSAGE_CHILDREN) : measurement::Cpu{};
  nlohmann::json cpu_phases, phases;
  const auto measure = [&](const char* phase, std::size_t items) {
    if (!enabled) return;
    const auto now = Clock::now();
    phases[phase] = {
        {"us", std::chrono::duration_cast<std::chrono::microseconds>(now - phase_started).count()},
        {"items", items}};
    phase_started = now;
    const auto process_end = measurement::cpu(RUSAGE_SELF);
    const auto child_end = measurement::cpu(RUSAGE_CHILDREN);
    cpu_phases[phase] = {
        {"process_user_us", process_end.user_us - process_cpu.user_us},
        {"process_system_us", process_end.system_us - process_cpu.system_us},
        {"child_user_us", child_end.user_us - child_cpu.user_us},
        {"child_system_us", child_end.system_us - child_cpu.system_us}};
    process_cpu = process_end;
    child_cpu = child_end;
  };
  std::int64_t tracker_start_wall = 0;
  std::int64_t tracker_cpu_us = 0;
  const auto emit = [&] {
    if (!enabled) return;
    const auto finished = Clock::now();
    const auto calls_json = [](const Frame& sample) {
      nlohmann::json calls = nlohmann::json::object();
      for (std::size_t index = 0; index < names.size(); ++index) {
        const auto& value = sample.calls[index];
        if (value.count) {
          calls[names[index]] = {value.count, value.total_us, value.min_us, value.max_us};
        }
      }
      return calls;
    };
    const auto model_json = [](const auto& runtime) {
      if (runtime.session == nullptr) return nlohmann::json(nullptr);
      nlohmann::json evidence = {
          {"id", runtime.session->model_id()},
          {"requested_provider", runtime.session->execution_provider()}};
      try {
        evidence["graph_providers"] = runtime.session->measured_graph_providers();
        const auto io = runtime.session->io_spec();
        if (!io.inputs.empty()) evidence["input_signature"] = io.inputs.front().shape;
      } catch (const std::exception& error) {
        evidence["probe_error"] = error.what();
      }
      return evidence;
    };
    nlohmann::json frames = nlohmann::json::array();
    for (const auto& pair : timing->pairs) {
      frames.push_back({{"i", pair.index}, {"pts", pair.timestamp_us},
                        {"detections", pair.detections}, {"candidates", pair.candidates},
                        {"tracks_before", pair.tracks_before}, {"tracks_after", pair.tracks_after},
                        {"calls", calls_json(pair)}});
    }
    const std::string record = nlohmann::json{
        {"session", measurement_session}, {"task", measurement_task},
        {"start_us", request.window.start_us}, {"end_us", request.window.end_us},
        {"width", request.frame_width}, {"height", request.frame_height},
        {"wall_start_us", started_wall}, {"tracker_start_wall_us", tracker_start_wall},
        {"tracker_thread_cpu_us", tracker_cpu_us},
        {"outlines", {{"batches", timing->outlines.batches},
                      {"windows", timing->outlines.windows},
                      {"limit", timing->outlines.limit}, {"peak", timing->outlines.peak},
                      {"elapsed_us", timing->outlines.elapsed_us},
                      {"cpu_us", timing->outlines.cpu_us}}},
        {"window_us", std::chrono::duration_cast<std::chrono::microseconds>(finished - started).count()},
        {"phases", phases}, {"pre_tracker", calls_json(timing->pre_tracker)},
        {"models", {{"detector", model_json(runtimes.detector)}, {"depth", model_json(runtimes.depth)},
                    {"embedding", model_json(runtimes.embedding)}}},
        {"pairs", std::move(frames)}}.dump();
    svp::progress::measurement_log("track_phase_cpu", nlohmann::json{
        {"start_us", request.window.start_us}, {"wall_start_us", started_wall},
        {"phases", cpu_phases}
    }.dump());
    const auto lock_start = Clock::now();
    auto lock = visual_entity_internal::lock_visible_stderr();
    const auto wait = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - lock_start);
    svp::progress::measurement_log("track_detail", record);
    svp::progress::measurement_log("track_log_wait", "session=" + std::string(measurement_session) +
        " start_us=" + std::to_string(request.window.start_us) +
        " wait_us=" + std::to_string(wait.count()));
  };
  VisualEntityWindowOutcome outcome;
  outcome.runtime_status = visual_entity_window_runtime_status(runtimes);
  std::optional<face_capture::FaceWindowCapture> face_window;
  WindowFaceFrames face_frames;
  if (request.faces) {
    if (!runtimes.faces) {
      throw face_capture::FaceCaptureError("a window that captures faces has no face models");
    }
    face_window.emplace(*runtimes.faces, *request.faces, request.window.timestamps_us,
                        request.ffmpeg_path);
    face_frames = {.width = request.faces->face_frame.width,
                   .height = request.faces->face_frame.height,
                   .stride = request.faces->stride,
                   .count = request.faces->sample_count,
                   .on_frame = [&](std::span<const std::uint8_t> rgb) {
                     check();
                     face_window->examine(rgb);
                   }};
  }
  if (!request.track_entities) {
    if (face_window) {
      const auto source_frames =
          decode_window_face_frames(request.source_path, request.ffmpeg_path,
                                    request.window.timestamps_us, face_frames);
      outcome.faces = face_window->finish(source_frames);
    }
    measure("faces", outcome.faces ? outcome.faces->samples.size() : 0);
    outcome.status = VisualEntityWindowStatus::faces_only;
    emit();
    return outcome;
  }
  const VisualEntityDetectorDiagnostics diagnostics_before =
      runtimes.detector.diagnostics;
  media::MediaIngestPlan decode_plan;
  decode_plan.source_path = request.source_path;
  auto decoded =
      face_window
          ? decode_visual_entity_window_with_faces(
                decode_plan, request.ffmpeg_path, request.frame_width, request.frame_height,
                request.window.timestamps_us, face_frames, identity.frame_catalog,
                kVisualEntityTrackingFramePurpose)
          : decode_visual_entity_window(
                decode_plan, request.ffmpeg_path, request.frame_width, request.frame_height,
                request.window.timestamps_us, identity.frame_catalog,
                kVisualEntityTrackingFramePurpose);
  measure("decode", decoded.frames.size());
  if (face_window) {
    // A face frame is the window frame at its stride.
    std::vector<std::optional<SourceFrameId>> source_frames;
    for (std::size_t index = 0; index < decoded.frames.size(); index += face_frames.stride) {
      source_frames.push_back(decoded.frames[index].source_frame);
    }
    outcome.faces = face_window->finish(source_frames);
    measure("faces", outcome.faces->samples.size());
  }
  apply_planned_identity(decoded.frames, identity);
  outcome.frames_attempted = static_cast<std::size_t>(decoded.frames_attempted);
  outcome.frames_decoded = static_cast<std::size_t>(decoded.frames_decoded);
  outcome.frames_missed = static_cast<std::size_t>(decoded.frames_missed);
  for (const auto& frame : decoded.frames) {
    outcome.decoded_timestamps_us.push_back(frame.timestamp_us);
    outcome.source_frames.push_back(frame.source_frame);
  }

  if (!decoded.decoding_succeeded || decoded.frames_missed != 0 || decoded.frames.size() < 2) {
    outcome.status = VisualEntityWindowStatus::decode_failed;
    outcome.failures.push_back(
        {"frame_decode", !decoded.decoding_succeeded
                             ? decoded.skipped_reason
                             : decoded.frames_missed != 0
                                   ? std::to_string(decoded.frames_missed) +
                                         " planned visual entity frame(s) did not decode"
                                   : "fewer than two visual entity frames were decoded"});
    emit();
    return outcome;
  }

  std::vector<std::uint16_t> window_depth;
  std::vector<std::string> depth_frame_ids;
  const auto proposal_frame_indices =
      select_visual_entity_depth_frames(decoded.frames, request.depth_schedule);
  std::vector<ExternalEntityProposal> detector_proposals = request.additional_proposals;
  if (runtimes.detector.session) {
    for (const auto& frame : decoded.frames) {
      check();
      try {
        for (const auto& detection : detect_visual_entities(runtimes.detector, frame)) {
          ExternalEntityProposal proposal;
          proposal.frame_id = frame.frame_id;
          std::copy(std::begin(detection.box_px), std::end(detection.box_px),
                    std::begin(proposal.box_px));
          proposal.confidence = detection.confidence;
          proposal.detector_category_index = detection.category_index;
          proposal.source = "objectness_detector";
          detector_proposals.push_back(std::move(proposal));
        }
      } catch (const std::exception& error) {
        outcome.failures.push_back({"objectness_detector", error.what()});
      }
    }
  }
  measure("detect", detector_proposals.size());
  outcome.detector_diagnostics =
      diagnostics_since(diagnostics_before, runtimes.detector.diagnostics);
  if (runtimes.depth.session) {
    const std::size_t depth_values_per_frame =
        static_cast<std::size_t>(request.frame_width) * request.frame_height;
    window_depth.reserve(proposal_frame_indices.size() * depth_values_per_frame);
    for (const auto frame_index : proposal_frame_indices) {
      check();
      const auto& frame = decoded.frames[frame_index];
      try {
        auto frame_depth = infer_depth_frame(runtimes.depth, frame);
        if (frame_depth.size() != depth_values_per_frame) {
          outcome.failures.push_back(
              {"depth_inference",
               "depth output dimensions did not match the canonical raster"});
          window_depth.clear();
          depth_frame_ids.clear();
          break;
        }
        window_depth.insert(window_depth.end(), frame_depth.begin(), frame_depth.end());
        depth_frame_ids.push_back(frame.frame_id);
      } catch (const std::exception& error) {
        outcome.failures.push_back({"depth_inference", error.what()});
        window_depth.clear();
        depth_frame_ids.clear();
        break;
      }
    }
  }

  measure("depth", depth_frame_ids.size());
  VisualEntityTrackerOptions tracker_options;
  // The dedicated sampling plan already owns temporal selection. Every
  // decoded observation must reach tracking; a second frame-count sampler
  // would recreate the five-frame coverage bug.
  tracker_options.keyframe_interval_frames = 1;
  tracker_options.embedding_model_id = request.embedding_model_id;
  tracker_options.execution_provider = request.execution_provider;
  tracker_options.embedding_threads = request.embedding_threads;
  tracker_options.embedding_runtime = &runtimes.embedding;
  tracker_options.external_proposals = std::move(detector_proposals);

  outcome.cut_evidence = detect_visual_entity_cuts(decoded.frames, request.cut_detection);
  std::vector<std::pair<std::string, std::int64_t>> cut_boundaries;
  for (const auto& evidence : outcome.cut_evidence) {
    if (evidence.is_cut) {
      cut_boundaries.emplace_back("visual_cut", evidence.timestamp_us);
      outcome.cut_timestamps_us.push_back(evidence.timestamp_us);
    }
  }

  measure("cuts", cut_boundaries.size());
  check();
  if (enabled) tracker_start_wall = svp::progress::measurement_wall_us();
  const auto cpu_start = enabled ? thread_cpu_us() : 0;
  try {
    // The tracker reads no model cache when an embedding runtime is given.
    outcome.tracker_result = run_visual_entity_tracker(
        decoded.frames, window_depth, depth_frame_ids, cut_boundaries,
        std::filesystem::path(), tracker_options);
  } catch (const std::exception& error) {
    outcome.failures.push_back({"visual_entity_tracker", error.what()});
    measure("tracker_error", decoded.frames.size());
    outcome.status = VisualEntityWindowStatus::tracker_failed;
    emit();
    return outcome;
  }
  if (enabled) tracker_cpu_us = thread_cpu_us() - cpu_start;
  measure("tracker", decoded.frames.size());
  emit();
  outcome.status = VisualEntityWindowStatus::tracked;
  return outcome;
}

}  // namespace svp::vision
