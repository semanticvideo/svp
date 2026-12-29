#include "engine/stage_tasks.hpp"

namespace svp::builder::engine {

StageStates run_picture_health_task(const StageTaskEnvironment& environment) {
  StageTaskContext task(environment);
  emit_stage_started(task.context(), ProgressStageId::picture_health);
  run_picture_health_stage(task.context(), stage_task_id(StageTaskKind::picture_health));
  emit_stage_completed(task.context(), ProgressStageId::picture_health);
  StageStates states;
  states[state_name::kFoundation] = json_state_bytes(task.output());
  return states;
}

}  // namespace svp::builder::engine
