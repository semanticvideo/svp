// Owned by Wave 2 area C (entity primary crops).
#include "svp/vision/entity_crop_cut.hpp"

#include <cstddef>

namespace svp::vision {

std::optional<EntityCropPixels> cut_entity_crop(const ColorRasterFrame& frame,
                                                const EntityCropJob& job) {
  if (frame.width != job.raster_width || frame.height != job.raster_height ||
      frame.pixels.size() != static_cast<std::size_t>(frame.width) * frame.height ||
      job.x0 < 0 || job.y0 < 0 || job.x1 > frame.width || job.y1 > frame.height ||
      job.x1 <= job.x0 || job.y1 <= job.y0) {
    return std::nullopt;
  }
  EntityCropPixels crop{.width = job.x1 - job.x0, .height = job.y1 - job.y0, .pixels = {}};
  crop.pixels.reserve(static_cast<std::size_t>(crop.width) * crop.height);
  for (int y = job.y0; y < job.y1; ++y) {
    const auto row = frame.pixels.begin() + static_cast<std::ptrdiff_t>(y) * frame.width;
    crop.pixels.insert(crop.pixels.end(), row + job.x0, row + job.x1);
  }
  return crop;
}

}  // namespace svp::vision
