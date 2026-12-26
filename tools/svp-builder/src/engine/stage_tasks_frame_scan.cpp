#include "engine/stage_tasks.hpp"
#include "engine/timeline_task_states.hpp"

namespace svp::builder::engine {

StageStates run_frame_scan_task(const StageTaskEnvironment& environment) {
  StageTaskContext task(environment);
  emit_stage_started(task.context(), ProgressStageId::frame_scan);
  const svp::vision::shot_detection::ShotDetectionResult shots =
      run_frame_scan_stage(task.context(), stage_task_id(StageTaskKind::frame_scan));
  emit_stage_completed(task.context(), ProgressStageId::frame_scan);
  StageStates states;
  states[state_name::kFoundation] = json_state_bytes(task.output());
  states[timeline_state::kShotDetection] =
      json_state_bytes(svp::vision::shot_detection::shot_detection_to_json(shots));
  return states;
}

}  // namespace svp::builder::engine
