#include "capture_provenance.hpp"
#include "engine/canonical_frames_codec.hpp"
#include "engine/frame_catalog_delta.hpp"
#include "engine/stage_tasks.hpp"
#include "engine/timeline_task_states.hpp"

namespace svp::builder::engine {
namespace {

StageStates foundation_states(StageTaskContext& task) {
  StageStates states;
  states[state_name::kFoundation] = json_state_bytes(task.output());
  states[state_name::kFrameCatalog] =
      json_state_bytes(frame_catalog_delta(task.context().frame_catalog));
  return states;
}

}  // namespace

StageStates run_inventory_task(const StageTaskEnvironment& environment) {
  // The media probe and ingest plan are made by the planner (every schedule
  // is computed from them); this task records the plan as the foundation
  // JSON's base, and the source's capture metadata (RC2 §18.3).
  write_capture_provenance(environment.options, environment.staging_dir);
  StageStates states;
  states[state_name::kFoundation] = json_state_bytes(environment.plan_json);
  return states;
}

// The color frames go to the timeline task, which writes the color and
// timeline sections once the shots are known.
StageStates run_color_task(const StageTaskEnvironment& environment) {
  StageTaskContext task(environment);
  emit_stage_started(task.context(), ProgressStageId::color);
  svp::vision::RealFrameSamplingResult sampled = run_foundation_color_stage(task.context());
  emit_stage_completed(task.context(), ProgressStageId::color);

  svp::vision::DecodedCanonicalFrames frames;
  frames.frames = std::move(sampled.input.frames);
  frames.decoding_attempted = sampled.real_decoding_attempted;
  frames.decoding_succeeded = sampled.real_decoding_succeeded;
  frames.frames_attempted = sampled.frames_attempted;
  frames.frames_decoded = sampled.frames_decoded;
  frames.frames_missed = sampled.frames_missed;
  frames.skipped_reason = sampled.skipped_reason;
  EncodedCanonicalFrames encoded = encode_canonical_frames(frames);

  StageStates states = foundation_states(task);
  states[timeline_state::kColorFramesIndex] = json_state_bytes(encoded.index);
  states[timeline_state::kColorFramePixels] = std::move(encoded.pixels);
  return states;
}

StageStates run_vision_plan_task(const StageTaskEnvironment& environment) {
  StageTaskContext task(environment);
  emit_stage_started(task.context(), ProgressStageId::vision_plan);
  run_vision_plan_stage(task.context());
  emit_stage_completed(task.context(), ProgressStageId::vision_plan);
  return foundation_states(task);
}

StageStates run_foundation_ocr_task(const StageTaskEnvironment& environment) {
  StageTaskContext task(environment);
  emit_stage_started(task.context(), ProgressStageId::ocr);
  run_foundation_ocr_stage(task.context());
  emit_stage_completed(task.context(), ProgressStageId::ocr);
  return foundation_states(task);
}

}  // namespace svp::builder::engine
