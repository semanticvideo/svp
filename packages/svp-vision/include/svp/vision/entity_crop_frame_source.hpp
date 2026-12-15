#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// Where entity crop jobs get their decoded frames.
// ffmpeg_entity_crop_frame_source decodes the source media with the same
// transforms the tracker and OCR used; tests substitute their own.

#include "svp/vision/color_frame_sampling.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace svp::vision {

struct EntityCropFrameSource {
  // The window's outputs at `output_ordinals` (strictly ascending), in
  // order; the leading ones only when the decode stopped early.
  std::function<std::vector<ColorRasterFrame>(const std::vector<std::int64_t>& timestamps_us,
                                              std::span<const std::size_t> output_ordinals,
                                              int width, int height)>
      decode_window;
  // nullopt when the seek yields no full frame.
  std::function<std::optional<ColorRasterFrame>(std::int64_t seek_us, int width, int height)>
      decode_seek;
};

[[nodiscard]] EntityCropFrameSource ffmpeg_entity_crop_frame_source(
    const std::filesystem::path& source_path, const std::filesystem::path& ffmpeg_path);

}  // namespace svp::vision
