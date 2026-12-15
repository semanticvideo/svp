#pragma once

#include "svp/exec/artifact_ref.hpp"
#include "svp/exec/task_graph.hpp"
#include "svp/exec/task_spec.hpp"
#include "svp/vision/entity_crop_embedding_work.hpp"
#include "svp/vision/tasks/embed_entity_crop_batch_parameters.hpp"
#include "svp/vision/tasks/entity_crop_batch_plan.hpp"
#include "svp/vision/tasks/item_batch_policy.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace svp::vision::tasks {

// Coordinator side of embed.entity_crop_batch.

inline constexpr std::string_view kEmbedEntityCropBatchLane = "embed.entity_crop_batch";

// Peak RSS of one task (admission, plan §3.5): a worker process holding
// nomic-embed-vision v1.5 peaked at 479 MiB embedding crops of shared window
// replays, against 476 MiB for keyframes the same day
// (svp-vision-dispatched-work-tests, SVP_DISPATCH_TEST_PEAK_RSS). The task
// keeps only the frames its crops need, at the canonical analysis raster,
// whose size is bounded, so neither the source nor the window's length grows
// it; the estimate leaves about a third above the measurement.
inline constexpr std::uint64_t kEmbedEntityCropBatchEstimatedPeakRssMb = 640;

struct EmbedEntityCropBatchTaskInputs {
  std::string build_session_id;
  std::vector<std::string> depends_on;
  // The source media, role kOcrFrameBatchSourceRole.
  svp::exec::ArtifactRef source;
  // The vision model's bundle (cached_model_ref).
  svp::exec::TaskModelRef model_ref;
  OnnxModelParameters model;
  std::uint32_t embedding_dim = 0;
  std::string ffmpeg_build;
  ItemBatchPolicy batch_policy;
};

// The validated TaskSpec for the crops at [batch.first, batch.first +
// batch.count) of `plan.order` (indices of `jobs`); their ordinals are those
// positions. Throws std::invalid_argument for a batch outside the order.
[[nodiscard]] svp::exec::TaskSpec make_embed_entity_crop_batch_task_spec(
    const EmbedEntityCropBatchTaskInputs& inputs, const std::vector<EntityCropJob>& jobs,
    const EntityCropBatchPlan& plan, const ItemBatch& batch);

[[nodiscard]] svp::exec::TaskOrderKey embed_entity_crop_batch_order_key(const ItemBatch& batch);

// Decodes a committed embed.entity_crop_batch result: one entry per spec
// crop, in spec order. Throws std::invalid_argument for outputs that do not
// match the spec.
[[nodiscard]] EntityCropVectors read_embed_entity_crop_batch_output(
    const svp::exec::TaskSpec& spec, const std::vector<svp::exec::ArtifactRef>& outputs,
    const std::vector<std::vector<std::byte>>& payloads);

}  // namespace svp::vision::tasks
