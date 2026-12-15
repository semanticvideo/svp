#include "engine/produced_embeddings_codec.hpp"
#include "engine/stage_tasks.hpp"
#include "engine/vision_task_states.hpp"
#include "package_embedding_stage.hpp"

#include <span>
#include <vector>

namespace svp::builder::engine {

StageStates run_embeddings_task(const StageTaskEnvironment& environment) {
  StageTaskContext task(environment);
  const std::string_view producer = stage_task_id(StageTaskKind::text_embeddings);
  const std::vector<std::byte> vectors =
      environment.results.state(producer, vision_state::kProducedEmbeddingVectors);
  const svp::vision::EmbeddingGenerationResult vision_lane = decode_produced_embeddings(
      environment.results.json_state(producer, vision_state::kProducedEmbeddings),
      std::span<const std::byte>(vectors));

  const PackageEmbeddingStageResult result = run_package_embedding_stage(
      task.context(), make_package_embedding_settings(environment.options), vision_lane,
      &environment);

  StageStates states;
  states[state_name::kFoundation] =
      json_state_bytes({{"package_embeddings", package_embedding_stage_result_to_json(result)}});
  return states;
}

}  // namespace svp::builder::engine
