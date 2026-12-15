// Owned by Wave 2 area C (entity primary crops).
#include "svp/vision/entity_crop_embedding_work.hpp"

#include "svp/vision/entity_crop_input.hpp"
#include "svp/vision/keyframe_embedding_work.hpp"

#include <string>
#include <utility>

namespace svp::vision {

EntityCropVectors embed_entity_crop_batch(const EntityCropSession& session,
                                          std::span<const EntityCropJob> jobs,
                                          const EntityCropFrameSource& frames,
                                          std::uint32_t embedding_dim,
                                          const EntityCropEmbeddingExecution& execution) {
  EntityCropVectors vectors(jobs.size());
  EntityCropBatchExecution decode = execution.decode;
  decode.can_start_decode = [&execution] {
    if (execution.check_continue) execution.check_continue();
    if (execution.model_unavailable && execution.model_unavailable()) return false;
    return !execution.decode.can_start_decode || execution.decode.can_start_decode();
  };
  (void)run_entity_crop_batch(
      jobs, frames, decode, [&](std::size_t job_index, EntityCropPixels&& pixels) {
        const std::vector<float> input = entity_crop_fit_model_input(pixels);
        const svp::models::OnnxSession* const model = session();
        if (model == nullptr) return;
        const std::scoped_lock lock(execution.inference);
        if (execution.check_continue) execution.check_continue();
        vectors[job_index] = embed_keyframe_input(*model, input, embedding_dim);
      });
  return vectors;
}

EntityCropVectors embed_entity_crops(const EntityCropSession& session,
                                     const std::vector<EntityCropJob>& jobs,
                                     const EntityCropEmbeddingRequest& request) {
  EntityCropVectors vectors(jobs.size());
  if (request.dispatcher && !jobs.empty()) {
    if (std::optional<EntityCropVectors> dispatched =
            request.dispatcher(jobs, request.model, request.embedding_dim)) {
      if (dispatched->size() != jobs.size()) {
        throw DispatchedWorkError("entity crop embeddings: " + std::to_string(dispatched->size()) +
                                  " outcomes for " + std::to_string(jobs.size()) + " crops");
      }
      for (std::size_t index = 0; index < jobs.size(); ++index) {
        const std::optional<std::vector<float>>& vector = (*dispatched)[index];
        if (vector && vector->size() != request.embedding_dim) {
          throw DispatchedWorkError("entity crop embeddings: the vector for crop " +
                                    std::to_string(index) + " has " +
                                    std::to_string(vector->size()) + " values, not " +
                                    std::to_string(request.embedding_dim));
        }
      }
      vectors = std::move(*dispatched);
    }
  }
  std::vector<EntityCropJob> remaining;
  std::vector<std::size_t> remaining_index;
  for (std::size_t index = 0; index < jobs.size(); ++index) {
    if (vectors[index]) continue;
    remaining.push_back(jobs[index]);
    remaining_index.push_back(index);
  }
  if (remaining.empty()) return vectors;
  EntityCropVectors local = embed_entity_crop_batch(session, remaining, request.frames,
                                                    request.embedding_dim, request.execution);
  for (std::size_t index = 0; index < remaining.size(); ++index) {
    vectors[remaining_index[index]] = std::move(local[index]);
  }
  return vectors;
}

}  // namespace svp::vision
