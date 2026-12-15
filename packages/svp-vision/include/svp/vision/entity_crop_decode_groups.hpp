#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// Which entity crop jobs one decode serves: the jobs of one tracking window,
// or of one seek time, at one raster. The batch runner decodes each group
// once (entity_crop_batch.hpp), and dispatched tasks keep a group together
// (svp/vision/tasks/entity_crop_batch_plan.hpp).

#include "svp/vision/entity_crop_job.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace svp::vision {

// Every job's index, in groups ordered by their first job, each listing its
// jobs in job order.
[[nodiscard]] std::vector<std::vector<std::size_t>> entity_crop_decode_groups(
    std::span<const EntityCropJob> jobs);

}  // namespace svp::vision
