// Rebuild a whole-stage task's committed inputs using the builder's codecs.
#include "engine/canonical_frames_codec.hpp"
#include "engine/package_task_states.hpp"
#include "engine/vision_task_states.hpp"
#include "package_final_stages.hpp"
#include "stage_context.hpp"
#include "svp/exec/output_digest.hpp"

std::vector<FramePayload> recorded_payloads(const json &row,
                                            const TaskResult &old) {
  std::vector<FramePayload> data;
  std::ifstream f(row.at("trace").get<std::string>(), std::ios::binary);
  f.seekg(row.at("offset").get<std::streamoff>());
  for (const auto &ref : old.outputs) {
    auto &b = data.emplace_back(ref.bytes);
    if (!f.read(reinterpret_cast<char *>(b.data()), b.size()) ||
        make_artifact_ref(b, ref.media_type, ref.role) != ref)
      throw std::runtime_error("invalid input bytes");
  }
  return data;
}

#include "stage_dispatch.hpp"
#include "svp/audio/sherpa_diarization.hpp"

void verify_validation_stage(const StageStates &states,
                             const BuildPipelineOptions &options) {
  const auto &bytes = states.at(package_state::kPackageResult);
  const auto result =
      package_stage_result_from_json(json::parse(bytes), options);
  if (!result.package_written || !result.validation_report_stored ||
      result.validation_report_json.value("status", "") != "valid")
    throw std::runtime_error("candidate package validation did not produce a "
                             "valid draft and stored report");
}

json package_task(const json &req, const fs::path &scratch) {
  CapturedStageContext captured(req, scratch);
  if (req.value("plan_only", false))
    return captured.graph(req);
  check(captured.options.source_path,
        artifact_ref_from_json(req.at("source_commit")));
  const auto &options = captured.options;
  const auto &stages = captured.stages;
  const auto &media = captured.media;
  const auto &plan_json = captured.media_json;
  const auto &threads = captured.threads;
  const auto &catalog = captured.catalog;
  const fs::path stage = options.staging_dir;
  if (!fs::create_directory(stage))
    throw std::runtime_error("staging path already exists");

  CommittedStageResults results;
  for (const auto &row : req.at("before")) {
    auto old = task_result_from_json(row.at("result"));
    auto data = recorded_payloads(row, old);
    if (!row.contains("scope")) {
      if (data.size() != 1)
        throw std::runtime_error("non-stage prerequisite payload shape");
      results.record_task_output(old.task_id, std::move(data.front()));
      continue;
    }
    auto products = decode_stage_products(old.outputs, data);
    restore_staging_scope(stage,
                          {row.at("scope").get<std::vector<std::string>>()},
                          products.staging);
    results.record(old.task_id, products);
  }
  auto spec = task_spec_from_json(req.at("spec"));
  auto found = std::find_if(
      captured.tasks.begin(), captured.tasks.end(), [&](const auto &task) {
        return stage_task_type(task.kind) == spec.task_type;
      });
  if (found == captured.tasks.end() ||
      json(found->scope.prefixes) != spec.parameters.at("staging_scope"))
    throw std::runtime_error("stage missing from candidate plan: " +
                             spec.task_type);
  const auto kind = found->kind;

  NullBuildProgressSink progress;
  PackageDraft draft(scratch);
  SteadyClock clock;
  std::optional<TrackingWindowPlan> tracking;
  std::optional<TrackingWindowProgress> tracking_progress;
  if (req.contains("source_ref") && kind == StageTaskKind::tracking) {
    tracking.emplace();
    captured.add_tracking(*tracking, req);
    std::set<std::string> restored;
    for (const auto &node : tracking->nodes)
      restored.insert(node.spec.task_id);
    tracking_progress.emplace(*tracking, progress, clock, true, restored);
  }
  if (req.contains("sherpa"))
    svp::audio::set_sherpa_bundled_lib_path(req.at("sherpa"));
  CapturedDispatch dispatch(req.value("nested", json::array()),
                            options.ffmpeg_path);
  auto vision_dispatch = dispatch.vision_dispatch();
  auto audio_dispatch = dispatch.audio_dispatch();
  const auto ocr =
      kind == StageTaskKind::ocr ? captured.ocr(req) : std::nullopt;
  StageTaskEnvironment env{
      .options = options,
      .stage_plan = stages,
      .plan = media,
      .plan_json = plan_json,
      .staging_dir = stage,
      .thread_plan = threads,
      .model_runtime_available = captured.model_runtime_available,
      .planned_catalog = catalog,
      .progress_sink = progress,
      .results = results,
      .package_draft = draft,
      .ocr_batches = ocr ? &*ocr : nullptr,
      .pp_ocr_sessions = std::make_shared<PpOcrSessionPool>(),
      .vision_dispatch = &vision_dispatch,
      .audio_dispatch = &audio_dispatch,
      .tracking_windows = tracking ? &*tracking : nullptr,
      .track_window_runtimes = std::make_shared<TrackWindowRuntimePool>(),
      .tracking_progress = tracking_progress ? &*tracking_progress : nullptr,
  };
  // The final writer can reuse the private draft its production validation
  // created. Rebuild that prerequisite outside the timed call.
  if (kind == StageTaskKind::package_write &&
      req.value("rebuild_draft", false)) {
    const auto report = stage / "provenance/validation.json";
    const auto saved = scratch / "captured-validation.json";
    fs::rename(report, saved);
    verify_validation_stage(run_stage_task(StageTaskKind::validation, env),
                            options);
    std::ifstream prior(saved, std::ios::binary), now(report, std::ios::binary);
    if (!prior || !now ||
        !std::equal(std::istreambuf_iterator<char>(prior), {},
                    std::istreambuf_iterator<char>(now), {}))
      throw std::runtime_error("reconstructed validation report differs");
  }
  if (req.contains("clock_epoch"))
    captured_time = req.at("clock_epoch").get<std::time_t>();
  auto t = BenchmarkClock::now();
  auto states = run_stage_task(kind, env);
  captured_time.reset();
  if (kind == StageTaskKind::validation)
    verify_validation_stage(states, options);
  dispatch.verify_consumed();
  StagingScope scope{
      spec.parameters.at("staging_scope").get<std::vector<std::string>>()};
  auto encoded = encode_stage_products(
      {capture_staging_scope(stage, scope), std::move(states)});
  double elapsed =
      std::chrono::duration<double, std::milli>(BenchmarkClock::now() - t)
          .count();
  if (kind == StageTaskKind::canonical_frames && !req.contains("result")) {
    auto decoded = decode_stage_products(encoded.outputs, encoded.payloads);
    const auto &index_bytes =
        decoded.states.at(vision_state::kCanonicalFramesIndex);
    const auto index = json::parse(
        std::string_view(reinterpret_cast<const char *>(index_bytes.data()),
                         index_bytes.size()));
    const auto &pixels = decoded.states.at(vision_state::kCanonicalFramePixels);
    const auto roundtrip =
        encode_canonical_frames(decode_canonical_frames_state(index, pixels));
    if (roundtrip.index != index || roundtrip.pixels != pixels)
      throw std::runtime_error(
          "fresh canonical frames failed codec validation");
  }
  TaskResult actual;
  actual.task_id = spec.task_id;
  actual.attempt = 1;
  actual.status = TaskStatus::succeeded;
  actual.execution.worker_session_id = "ws_benchmark";
  actual.outputs = encoded.outputs;
  actual.output_digest = compute_output_digest(actual.outputs);
  if (req.contains("result")) {
    const auto old = task_result_from_json(req.at("result"));
    if (actual.outputs != old.outputs ||
        actual.output_digest != old.output_digest)
      throw std::runtime_error("changed stage outputs " + spec.task_type + " " +
                               task_result_to_json(actual).dump());
  }
  std::ofstream f(scratch / "actual", std::ios::binary);
  for (auto &b : encoded.payloads)
    f.write(reinterpret_cast<const char *>(b.data()), b.size());
  f.close();
  if (!f)
    throw std::runtime_error("failed to save stage output");
  return {{"elapsed_ms", elapsed}, {"result", task_result_to_json(actual)}};
}
