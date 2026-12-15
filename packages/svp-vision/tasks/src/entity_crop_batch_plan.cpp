#include "svp/vision/tasks/entity_crop_batch_plan.hpp"

#include "svp/vision/entity_crop_decode_groups.hpp"
#include "svp/vision/tasks/embed_entity_crop_batch_parameters.hpp"

#include <algorithm>

namespace svp::vision::tasks {

EntityCropBatchPlan plan_entity_crop_batches(std::span<const EntityCropJob> jobs,
                                             const ItemBatchPolicy& policy,
                                             std::size_t fleet_slots,
                                             std::uint32_t embedding_dim) {
  validate_item_batch_policy(policy);
  EntityCropBatchPlan plan;
  plan.order.reserve(jobs.size());
  const std::uint64_t largest = item_batch_size_by_time(policy);
  const std::uint64_t planned_batches =
      std::max<std::size_t>(1, fleet_slots) * kEntityCropBatchesPerSlot;
  const std::uint64_t share =
      std::min<std::uint64_t>(largest, (jobs.size() + planned_batches - 1) / planned_batches);
  const std::uint64_t vector_bytes = std::uint64_t{embedding_dim} * sizeof(float);

  ItemBatch batch;
  std::uint64_t parameter_bytes = 0;
  const auto close_batch = [&] {
    if (batch.count > 0) plan.batches.push_back(batch);
    batch = {.first = plan.order.size(), .count = 0};
    parameter_bytes = 0;
  };
  for (const std::vector<std::size_t>& group : entity_crop_decode_groups(jobs)) {
    if (batch.count + group.size() > share) close_batch();
    const std::uint64_t decode_bytes =
        embed_entity_crop_decode_parameter_bytes(jobs[group.front()]);
    // The decode is written once in each batch that holds any of its crops.
    bool decode_written = false;
    for (const std::size_t index : group) {
      const std::uint64_t crop_bytes =
          embed_entity_crop_parameter_bytes({.ordinal = plan.order.size(), .job = jobs[index]});
      const std::uint64_t added = crop_bytes + (decode_written ? 0 : decode_bytes);
      if (batch.count > 0 && (batch.count + 1 > largest ||
                              parameter_bytes + added > policy.max_parameter_bytes ||
                              (batch.count + 1) * vector_bytes > policy.max_result_bytes)) {
        close_batch();
        decode_written = false;
      }
      parameter_bytes += crop_bytes + (decode_written ? 0 : decode_bytes);
      decode_written = true;
      plan.order.push_back(index);
      ++batch.count;
    }
  }
  close_batch();
  return plan;
}

}  // namespace svp::vision::tasks
