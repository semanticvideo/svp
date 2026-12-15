#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// Cuts a job's box out of its decoded frame: the half-open box, with no
// context pixels.

#include "svp/vision/color_frame_sampling.hpp"
#include "svp/vision/entity_crop_job.hpp"

#include <optional>

namespace svp::vision {

// nullopt when the frame is not the job's raster or the box is not inside it.
[[nodiscard]] std::optional<EntityCropPixels> cut_entity_crop(const ColorRasterFrame& frame,
                                                              const EntityCropJob& job);

}  // namespace svp::vision
