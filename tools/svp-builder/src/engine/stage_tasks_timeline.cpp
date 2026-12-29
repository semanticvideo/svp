#include "engine/canonical_frames_codec.hpp"
#include "engine/frame_catalog_delta.hpp"
#include "engine/frame_plan_extension.hpp"
#include "engine/stage_tasks.hpp"
#include "engine/timeline_task_states.hpp"

namespace svp::builder::engine {
namespace {

svp::vision::RealFrameSamplingResult committed_color_frames(
    const StageTaskEnvironment& environment) {
  const std::string_view task_id = stage_task_id(StageTaskKind::color);
  svp::vision::DecodedCanonicalFrames decoded = decode_canonical_frames_state(
      environment.results.json_state(task_id, timeline_state::kColorFramesIndex),
      environment.results.state(task_id, timeline_state::kColorFramePixels));
  svp::vision::RealFrameSamplingResult color;
  color.input.frames = std::move(decoded.frames);
  color.real_decoding_attempted = decoded.decoding_attempted;
  color.real_decoding_succeeded = decoded.decoding_succeeded;
  color.frames_attempted = decoded.frames_attempted;
  color.frames_decoded = decoded.frames_decoded;
  color.frames_missed = decoded.frames_missed;
  color.skipped_reason = decoded.skipped_reason;
  return color;
}

}  // namespace

StageStates run_timeline_task(const StageTaskEnvironment& environment) {
  StageTaskContext task(environment);
  const svp::vision::shot_detection::ShotDetectionResult shots =
      svp::vision::shot_detection::shot_detection_from_json(environment.results.json_state(
          stage_task_id(StageTaskKind::frame_scan), timeline_state::kShotDetection));
  emit_stage_started(task.context(), ProgressStageId::timeline);
  const std::vector<std::int64_t> added =
      run_timeline_stage(task.context(), committed_color_frames(environment), shots);
  emit_stage_completed(task.context(), ProgressStageId::timeline);

  StageStates states;
  states[state_name::kFoundation] = json_state_bytes(task.output());
  states[state_name::kFrameCatalog] =
      json_state_bytes(frame_catalog_delta(task.context().frame_catalog));
  states[timeline_state::kFramePlanExtension] = json_state_bytes(
      frame_plan_extension_to_json(added, svp::vision::kShotBoundaryFramePurpose));
  return states;
}

}  // namespace svp::builder::engine
