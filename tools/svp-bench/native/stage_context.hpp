#pragma once

#include "audio_stage.hpp"
#include "build_frame_plan.hpp"
#include "engine/build_task_graph.hpp"
#include "engine/stage_tasks.hpp"
#include "engine/tracking_window_progress.hpp"
#include "svp/models/runtime.hpp"
#include "svp/vision/tasks/ocr_frame_batch_spec.hpp"

using namespace svp::builder;
using namespace svp::builder::engine;

struct CapturedStageContext {
  BuildPipelineOptions options;
  BuildStageExecutionPlan stages;
  svp::media::MediaIngestPlan media;
  json media_json;
  svp::models::ThreadPlan threads;
  svp::vision::FrameCatalog catalog;
  bool model_runtime_available;
  std::vector<PlannedStageTask> tasks;

  CapturedStageContext(const json &req, const fs::path &scratch) {
    options.source_path = req.at("source");
    options.ffprobe_path = req.at("ffprobe");
    options.ffmpeg_path = req.at("ffmpeg");
    options.model_cache_dir =
        req.value("models", svp::models::model_cache_root().string());
    options.output_path =
        req.value("package", (scratch / "package.svp").string());
    options.staging_dir = req.value("stage", (scratch / "stage").string());
    options.quiet = true;
    threads = svp::models::thread_plan_from_json(req.at("threads"));
    stages = execution_plan_for_stage(options.stop_after);

    auto probe = req.contains("probe")
                     ? svp::media::parse_media_probe_json(req.at("probe"),
                                                          options.source_path)
                     : svp::media::probe_media_with_ffprobe(
                           options.source_path, options.ffprobe_path);
    media = svp::media::build_media_ingest_plan(options.source_path,
                                                std::move(probe));
    media_json = svp::media::media_ingest_plan_to_json(media);
    model_runtime_available = svp::models::OnnxSession::is_available();
    plan_build_frames(catalog, stages, media, options.visual_tracking_quality,
                      model_runtime_available);
    const auto policy = builder_concurrency_policy(options.performance, 1);
    tasks = plan_stage_tasks({
        .stage_plan = stages,
        .serial_pipeline = options.serial_pipeline,
        .single_video_heavy_lanes = policy.single_video_heavy_lanes,
        .microphone_stream_mode =
            audio_uses_microphone_path(options, media, model_runtime_available),
    });
  }

  void add_tracking(TrackingWindowPlan &out, const json &req) const {
    auto source = artifact_ref_from_json(req.at("source_ref"));
    auto work = plan_tracking_work({
        options,
        stages,
        media,
        media_json,
        threads,
        model_runtime_available,
        source.blake3,
        source.bytes,
    });
    if (!work || work->source != source)
      throw std::runtime_error("tracking planner inputs differ");
    out = make_tracking_window_plan(std::move(*work), {}, req.at("session"),
                                    catalog,
                                    req.value("tracking_ordered", false)
                                        ? TrackingWindowSchedule::stage_ordered
                                        : TrackingWindowSchedule::independent,
                                    tasks);
  }

  std::optional<OcrFrameBatchPlan> ocr(const json &req) const {
    if (!req.contains("ocr"))
      return std::nullopt;
    const auto &captured = req.at("ocr");
    if (captured.empty())
      return std::nullopt;
    const auto first = task_spec_from_json(captured.at(0));
    const auto &source = first.inputs.at("source");
    auto work = plan_ocr_work({
        options,
        stages,
        media,
        media_json,
        threads,
        model_runtime_available,
        source.blake3,
        source.bytes,
    });
    if (!work)
      throw std::runtime_error("no candidate OCR plan");
    std::vector<std::string> ids;
    for (const auto &spec : captured)
      ids.push_back(spec.at("task_id"));
    auto batches = ocr_batches_from_task_ids(ids, work->samples.samples.size());
    if (!batches)
      throw std::runtime_error("no matching OCR batch partition");
    auto planned = make_ocr_frame_batch_plan_from_batches(
        std::move(*work), *batches, {}, first.build_session_id,
        first.depends_on);
    if (planned.nodes.size() != captured.size())
      throw std::runtime_error("OCR plan count");
    for (std::size_t i = 0; i < planned.nodes.size(); ++i) {
      const auto old = task_spec_from_json(captured.at(i));
      const auto &spec = planned.nodes[i].spec;
      if (old.task_id != spec.task_id || old.parameters != spec.parameters ||
          old.inputs != spec.inputs || old.model_refs != spec.model_refs)
        throw std::runtime_error("OCR planner inputs differ");
    }
    return planned;
  }

  json graph(const json &req) const {
    const auto session = req.at("session").get<std::string>();
    const auto inputs = req.at("build_inputs_blake3").get<std::string>();
    std::optional<TrackingWindowPlan> tracking;
    if (req.contains("source_ref")) {
      tracking.emplace();
      add_tracking(*tracking, req);
    }
    auto batches = ocr(req);
    const auto plan = make_split_build_task_graph(
        tasks, session, inputs,
        {batches ? &*batches : nullptr, tracking ? &*tracking : nullptr});
    json nodes = json::array();
    for (std::size_t i = 0; i < plan.size(); ++i) {
      const auto &node = plan.node(i);
      nodes.push_back({{"spec", task_spec_to_json(node.spec)},
                       {"lane", node.order_key.lane},
                       {"ordinals", node.order_key.ordinals}});
    }
    return nodes;
  }
};
