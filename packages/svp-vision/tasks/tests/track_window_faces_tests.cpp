// track.window tasks that capture faces: the parameters say everything a
// worker needs and refuse what another policy or model would need, the
// estimate grows with the face frame, and a task without faces is the one it
// always was.

#include "svp/exec/blake3_digest.hpp"
#include "svp/models/reference_processor_model_ids.hpp"
#include "svp/vision/face_capture/face_sampling.hpp"
#include "svp/vision/frame_catalog.hpp"
#include "svp/vision/tasks/track_window_parameters.hpp"
#include "svp/vision/tasks/track_window_spec.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

using namespace svp::vision;
using namespace svp::vision::tasks;
namespace faces = svp::vision::face_capture;

constexpr std::int64_t kDurationUs = 45'000'000;

void require(bool condition, const std::string& what) {
  if (!condition) throw std::runtime_error(what);
}

struct Run {
  VisualEntityPipelineOptions options;
  VisualEntityPipelinePlan plan;
};

Run run_of(VisualTrackingQuality quality, std::optional<faces::FrameSize> face_frame) {
  Run run;
  run.options.quality = quality;
  run.options.detector.threads = {.intra_op = 4, .inter_op = 1};
  run.options.depth_threads = {.intra_op = 3, .inter_op = 1};
  run.options.embedding_threads = {.intra_op = 2, .inter_op = 1};
  const VisualTrackingQuality window_quality =
      visual_tracking_enabled(quality) ? quality : kDefaultVisualTrackingQuality;
  const auto policy = visual_tracking_quality_policy(window_quality);
  run.plan.sampling = visual_entity_sampling_options(policy);
  run.plan.depth_schedule.periodic_interval_us = policy.depth_interval_us;
  run.plan.duration_us = kDurationUs;
  run.plan.windows = make_visual_entity_sampling_plan(kDurationUs, run.plan.sampling);
  if (face_frame) {
    run.options.faces.emplace();
    run.options.faces->models.threads = {.intra_op = 4, .inter_op = 1};
    run.plan.faces = faces::FaceCaptureParameters{
        .tracker_quality = std::string(visual_tracking_quality_name(window_quality)),
        .sampling = faces::make_face_sampling_plan(kDurationUs, run.plan.sampling),
        .source_display = *face_frame,
        .face_frame = *face_frame};
    run.plan.face_raster = {640, 360};
  }
  return run;
}

svp::exec::TaskSpec spec_of(const Run& run, std::size_t window) {
  FrameCatalog catalog;
  for (const auto& planned : run.plan.windows) {
    for (const std::int64_t timestamp : planned.timestamps_us) {
      (void)catalog.register_frame(timestamp, kVisualEntityTrackingFramePurpose);
    }
  }
  catalog.lock_to_plan();
  svp::exec::Blake3Digest source{};
  source.fill(0x11);
  return make_track_window_task_spec(
      TrackWindowTaskInputs{.build_session_id = "bs_test",
                            .depends_on = {},
                            .source = {.blake3 = source,
                                       .bytes = 4096,
                                       .media_type = "application/octet-stream",
                                       .role = std::string(kTrackWindowSourceRole)},
                            .model_refs = {},
                            .options = run.options,
                            .frame_width = 640,
                            .frame_height = 360,
                            .ffmpeg_build = "b3:" + std::string(64, 'c'),
                            .cost = {.estimated_seconds_per_frame = 0.5}},
      run.plan, window, catalog);
}

bool refused(const nlohmann::json& parameters) {
  return validate_track_window_parameters(parameters).has_value();
}

void parameters_carry_the_faces() {
  for (const auto quality : {VisualTrackingQuality::medium, VisualTrackingQuality::off}) {
    const Run run = run_of(quality, faces::FrameSize{1920, 1080});
    for (std::size_t window = 0; window < run.plan.windows.size(); ++window) {
      const nlohmann::json value = spec_of(run, window).parameters;
      const TrackWindowParameters parameters = track_window_parameters_from_json(value);
      require(track_window_parameters_to_json(parameters) == value, "parameters round trip");
      require(parameters.faces.has_value(), "the window captures faces");
      const faces::FaceWindowRequest& request = parameters.faces->request;
      require(request.stride == run.plan.faces->sampling.stride &&
                  request.sample_count ==
                      faces::face_samples_of_window(run.plan.faces->sampling, window).size() &&
                  request.face_frame == run.plan.faces->face_frame &&
                  request.source_display == run.plan.faces->source_display,
              "with the plan's own samples and sizes");
      require(parameters.faces->models == run.options.faces->models, "and threads");
      require(parameters.faces->track_entities == visual_tracking_enabled(quality),
              "and says whether it also tracks");
    }
  }
}

void what_this_runtime_cannot_do_is_refused() {
  const nlohmann::json good =
      spec_of(run_of(VisualTrackingQuality::medium, faces::FrameSize{1920, 1080}), 0).parameters;
  require(!refused(good), "the builder's parameters pass");
  const auto with = [&](const char* member, nlohmann::json value) {
    nlohmann::json changed = good;
    changed["faces"][member] = std::move(value);
    return changed;
  };
  require(refused(with("policy_id", "face_capture_v0")), "another policy");
  require(refused(with("detector_model_id", "model_other")), "another detector");
  require(refused(with("matcher_model_id", "model_other")), "another matcher");
  require(refused(with("face_frame", {{"width", 1280}, {"height", 720}})),
          "a face frame the source does not give");
  require(refused(with("stride", 0)), "no stride");
  require(refused(with("sample_count", 10'000)), "more samples than the window has");
  require(refused(with("extra", 1)), "an unknown member");
  require(refused(with("threads", {{"intra_op", 0}, {"inter_op", 1}})),
          "a thread count the worker would choose");
}

void the_estimate_follows_the_work() {
  const auto memory = [](VisualTrackingQuality quality,
                         std::optional<faces::FrameSize> face_frame) {
    return spec_of(run_of(quality, face_frame), 0).resources.est_peak_rss_mb;
  };
  constexpr faces::FrameSize kHd{1920, 1080};
  constexpr faces::FrameSize kUhd{3840, 2160};
  const auto tracking = memory(VisualTrackingQuality::medium, std::nullopt);
  require(memory(VisualTrackingQuality::medium, kHd) ==
              tracking + track_window_faces_estimated_peak_rss_mb(kHd),
          "faces add their share to a tracked window");
  require(memory(VisualTrackingQuality::medium, kUhd) > memory(VisualTrackingQuality::medium, kHd),
          "a larger face frame needs more");
  require(memory(VisualTrackingQuality::off, kHd) ==
              track_window_faces_estimated_peak_rss_mb(kHd),
          "a window that only looks for faces loads no tracker");
}

void a_window_without_faces_is_unchanged() {
  const auto spec = spec_of(run_of(VisualTrackingQuality::medium, std::nullopt), 0);
  require(!spec.parameters.contains("faces") && spec.task_type_version == kTrackWindowTaskTypeVersion,
          "no face member, and the one version of the task");
}

}  // namespace

int main() {
  try {
    parameters_carry_the_faces();
    what_this_runtime_cannot_do_is_refused();
    the_estimate_follows_the_work();
    a_window_without_faces_is_unchanged();
  } catch (const std::exception& error) {
    std::cerr << "FAILED: " << error.what() << '\n';
    return 1;
  }
  std::cout << "All track.window face tests passed.\n";
  return 0;
}
