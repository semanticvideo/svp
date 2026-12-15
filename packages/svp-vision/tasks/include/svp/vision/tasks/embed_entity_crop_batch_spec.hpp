#pragma once

#include "svp/exec/artifact_ref.hpp"
#include "svp/exec/task_graph.hpp"
#include "svp/exec/task_spec.hpp"
#include "svp/vision/entity_crop_embedding_work.hpp"
#include "svp/vision/tasks/embed_entity_crop_batch_parameters.hpp"
#include "svp/vision/tasks/entity_crop_batch_plan.hpp"
#include "svp/vision/tasks/item_batch_policy.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace svp::vision::tasks {

// Coordinator side of embed.entity_crop_batch.

inline constexpr std::string_view kEmbedEntityCropBatchLane = "embed.entity_crop_batch";

// Decoders one task runs at once. One, so the decoders on a Mac are never
// more than the crop slots it was given, which are the only number that says
// how much of this work it can take. A decoder already spreads its work over
// the Mac's CPUs by itself, and a Mac with several slots decodes on each.
inline constexpr std::size_t kEmbedEntityCropBatchDecodeLanes = 1;

// Peak RSS of the runtime process running one task, without its decoders: a
// worker process holding nomic-embed-vision v1.5 peaked at 479 MiB embedding
// crops of shared window replays, against 476 MiB for keyframes the same day
// (svp-vision-dispatched-work-tests, SVP_DISPATCH_TEST_PEAK_RSS). The process
// keeps only the frames its crops need, at the canonical analysis raster,
// whose size is bounded, so neither the source nor the window's length grows
// this part; it leaves about a third above the measurement.
inline constexpr std::uint64_t kEmbedEntityCropBatchProcessPeakRssMb = 640;

// Peak memory of one task (admission, plan §3.5): its process and its
// decoders, which do grow with the source (source_decoder_memory.hpp).
// Throws std::invalid_argument when the source's size is not positive.
[[nodiscard]] std::uint64_t embed_entity_crop_batch_estimated_peak_mb(int source_width,
                                                                      int source_height);

struct EmbedEntityCropBatchTaskInputs {
  std::string build_session_id;
  std::vector<std::string> depends_on;
  // The source media, role kOcrFrameBatchSourceRole.
  svp::exec::ArtifactRef source;
  // The source's stored frame size, which its decoders' memory follows.
  int source_width = 0;
  int source_height = 0;
  // The vision model's bundle (cached_model_ref).
  svp::exec::TaskModelRef model_ref;
  OnnxModelParameters model;
  std::uint32_t embedding_dim = 0;
  std::string ffmpeg_build;
  ItemBatchPolicy batch_policy;
};

// The validated TaskSpec for the crops at [batch.first, batch.first +
// batch.count) of `plan.order` (indices of `jobs`); their ordinals are those
// positions. Throws std::invalid_argument for a batch outside the order or a
// source without a size.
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
