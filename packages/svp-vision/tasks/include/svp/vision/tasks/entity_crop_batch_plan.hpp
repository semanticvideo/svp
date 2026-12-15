#pragma once

// How the entity crops of one dispatch are cut into embed.entity_crop_batch
// tasks: in an order that keeps the crops of one decode (a tracking window,
// or a seek time) together, and in batches that do not split a decode, so a
// window is decoded by one task.
//
// The crops are the last work of a build: nothing runs after them that could
// cover an executor that finishes late. So a batch holds a share of this
// dispatch, not kItemTaskTargetSeconds of work, which would leave most
// executors without any. The partition never changes the output: every crop's
// vector is placed by its position in the order.

#include "svp/vision/entity_crop_job.hpp"
#include "svp/vision/tasks/item_batch_policy.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace svp::vision::tasks {

// Batches planned for each slot of the fleet. With one, a slot that starts
// late (a worker session loads its model first) or runs slower delays the end
// by its whole share; with two, the others take its second batch. Each more
// batch costs its slot a decode with no inference beside it, at the batch's
// start.
inline constexpr std::size_t kEntityCropBatchesPerSlot = 2;

struct EntityCropBatchPlan {
  // Indices of the dispatch's jobs, the jobs of one decode together.
  std::vector<std::size_t> order;
  // Runs of `order`, covering it.
  std::vector<ItemBatch> batches;
};

// `fleet_slots` is how many of these tasks every executor together runs at
// once, from their measured capacities (at least 1 is assumed). A decode's
// crops go into one batch unless they alone exceed the policy's time or byte
// limits. Throws std::invalid_argument for an invalid policy.
[[nodiscard]] EntityCropBatchPlan plan_entity_crop_batches(std::span<const EntityCropJob> jobs,
                                                           const ItemBatchPolicy& policy,
                                                           std::size_t fleet_slots,
                                                           std::uint32_t embedding_dim);

}  // namespace svp::vision::tasks
