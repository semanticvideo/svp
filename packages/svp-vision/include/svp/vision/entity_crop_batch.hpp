#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// Crops a batch of entity crop jobs with shared decodes. Jobs that share one
// decode (one tracking window, or one seek time, at one raster) are decoded
// once and cropped together; a job the shared decode cannot supply is
// retried alone with its own decode. Decode groups run on parallel lanes,
// and every result is placed by its job index, so the crops are the same
// whatever the lane count or retry order.

#include "svp/vision/entity_crop_frame_source.hpp"
#include "svp/vision/entity_crop_job.hpp"

#include <cstddef>
#include <functional>
#include <span>
#include <vector>

namespace svp::vision {

struct EntityCropBatchExecution {
  // Decode groups run on up to this many lanes.
  std::size_t parallel_groups = 1;
  // Checked before an extra lane takes another group; false holds it back.
  std::function<bool()> can_start_parallel_group;
  // Checked before every decode, a retry's included, from any lane. False
  // ends the batch: what is not decoded yet yields no crop. A throw ends it
  // too and leaves run_entity_crop_batch. May be empty.
  std::function<bool()> can_start_decode;
};

// Crops every job. `on_crop(job_index, pixels)` is called once per job that
// yields a crop, from any lane and in no particular order; the index is the
// job's position in `jobs`. Returns the indices of jobs that yielded no
// crop, ascending.
[[nodiscard]] std::vector<std::size_t> run_entity_crop_batch(
    std::span<const EntityCropJob> jobs, const EntityCropFrameSource& frames,
    const EntityCropBatchExecution& execution,
    const std::function<void(std::size_t job_index, EntityCropPixels&& pixels)>& on_crop);

}  // namespace svp::vision
