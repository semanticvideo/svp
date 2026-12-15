#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// The vectors of a batch of entity crops (dispatched_work.hpp): decode and
// cut each crop (entity_crop_batch.hpp), fit it to the model input
// (entity_crop_input.hpp), run the vision model, and L2-normalize the vector
// (keyframe_embedding_work.hpp). The embedding join and the
// embed.entity_crop_batch task both run embed_entity_crop_batch, so a vector
// a worker computes is the vector the join itself would have committed.

#include "svp/models/runtime.hpp"
#include "svp/vision/dispatched_work.hpp"
#include "svp/vision/entity_crop_batch.hpp"
#include "svp/vision/entity_crop_frame_source.hpp"
#include "svp/vision/entity_crop_job.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <vector>

namespace svp::vision {

// One entry per job, in job order: its vector, or nullopt when the crop could
// not be decoded or embedded.
using EntityCropVectors = std::vector<std::optional<std::vector<float>>>;

// The vision model the crops run on: waits while it loads, so the crops are
// decoded meanwhile; null when it cannot be loaded, and then no crop gets a
// vector. Called from any lane, for every crop.
using EntityCropSession = std::function<const svp::models::OnnxSession*()>;

struct EntityCropEmbeddingExecution {
  EntityCropBatchExecution decode;
  // Held for each inference: the crops run one at a time, in any order, and
  // take turns with whatever else holds it.
  std::mutex& inference;
  // Called before each decode and each inference, from any lane; a throw ends
  // the batch. May be empty.
  std::function<void()> check_continue;
  // True once the session is known not to load; never waits for it. Nothing
  // more is decoded then, as no crop can get a vector. Called from any lane.
  // May be empty.
  std::function<bool()> model_unavailable;
};

[[nodiscard]] EntityCropVectors embed_entity_crop_batch(
    const EntityCropSession& session, std::span<const EntityCropJob> jobs,
    const EntityCropFrameSource& frames, std::uint32_t embedding_dim,
    const EntityCropEmbeddingExecution& execution);

// Embeds every crop with `model` into `embedding_dim` values and returns one
// entry per job, in job order; nullopt when the crops must be embedded by the
// caller itself. Throws DispatchedWorkError when it cannot deliver.
using EntityCropEmbeddingDispatcher = std::function<std::optional<EntityCropVectors>(
    const std::vector<EntityCropJob>& jobs, const DispatchedModel& model,
    std::uint32_t embedding_dim)>;

struct EntityCropEmbeddingRequest {
  EntityCropFrameSource frames;
  std::uint32_t embedding_dim = 0;
  EntityCropEmbeddingExecution execution;
  // Empty: every crop is embedded here.
  EntityCropEmbeddingDispatcher dispatcher;
  // What `session` is loaded with, for the dispatcher.
  DispatchedModel model;
};

// Every crop's vector: the dispatcher's where it delivered one, and
// otherwise embedded here, so a crop without a vector is one this Mac could
// not embed. Throws DispatchedWorkError when the dispatcher cannot deliver
// or returns a wrong count or size.
[[nodiscard]] EntityCropVectors embed_entity_crops(const EntityCropSession& session,
                                                   const std::vector<EntityCropJob>& jobs,
                                                   const EntityCropEmbeddingRequest& request);

}  // namespace svp::vision
