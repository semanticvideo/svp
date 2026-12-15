// Owned by Wave 2 area C (entity primary crops).
#include "svp/vision/entity_crop_frame_source.hpp"

#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/visual_entity_frame_decoder.hpp"

#include <string>
#include <utility>

namespace svp::vision {

EntityCropFrameSource ffmpeg_entity_crop_frame_source(
    const std::filesystem::path& source_path, const std::filesystem::path& ffmpeg_path) {
  return {
      .decode_window =
          [source_path, ffmpeg_path](const std::vector<std::int64_t>& timestamps_us,
                                     std::span<const std::size_t> output_ordinals, int width,
                                     int height) {
            return decode_visual_entity_window_outputs(source_path, ffmpeg_path, width, height,
                                                       timestamps_us, output_ordinals);
          },
      .decode_seek = [source_path, ffmpeg_path](std::int64_t seek_us, int width,
                                                int height) -> std::optional<ColorRasterFrame> {
        std::string error;
        std::vector<Srgb8Pixel> pixels =
            decode_rgb_frame_at(ffmpeg_path, source_path, seek_us, width, height, error);
        if (pixels.empty()) return std::nullopt;
        return ColorRasterFrame{"", seek_us, width, height, true, std::move(pixels)};
      }};
}

}  // namespace svp::vision
