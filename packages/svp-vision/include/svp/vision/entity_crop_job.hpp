#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// One entity primary crop to prepare (RC2 §16.2.7 item 5): the decode that
// produced its evidence and the box to cut from it, and the cut pixels.
//   - a spatial region replays its owning tracking window
//     (decode_visual_entity_window_outputs over the window's timestamps,
//     stopped after the last output needed) and takes the window's output at
//     the region's ordinal;
//   - a text region replays OCR's single-frame seek (decode_rgb_frame_at at
//     the requested sample time), at the canonical analysis raster its
//     bbox_px is in.

#include "svp/vision/color_frame_sampling.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

namespace svp::vision {

// Replays the owning tracking window and takes its output at
// `output_ordinal`.
struct EntityCropWindowReplay {
  std::size_t window_index = 0;
  std::vector<std::int64_t> timestamps_us;
  std::size_t output_ordinal = 0;

  bool operator==(const EntityCropWindowReplay&) const = default;
};

// Replays OCR's single-frame seek at `seek_us`.
struct EntityCropSampleSeek {
  std::int64_t seek_us = 0;

  bool operator==(const EntityCropSampleSeek&) const = default;
};

struct EntityCropJob {
  std::variant<EntityCropWindowReplay, EntityCropSampleSeek> decode;
  // The canonical analysis raster the box is in.
  int raster_width = 0;
  int raster_height = 0;
  // Half-open bounds [x0, x1) x [y0, y1), inside the raster.
  int x0 = 0;
  int y0 = 0;
  int x1 = 0;
  int y1 = 0;

  bool operator==(const EntityCropJob&) const = default;
};

struct EntityCropPixels {
  int width = 0;
  int height = 0;
  // Row-major sRGB8.
  std::vector<Srgb8Pixel> pixels;

  bool operator==(const EntityCropPixels& other) const {
    return width == other.width && height == other.height &&
           std::equal(pixels.begin(), pixels.end(), other.pixels.begin(), other.pixels.end(),
                      [](const Srgb8Pixel& left, const Srgb8Pixel& right) {
                        return left.r == right.r && left.g == right.g && left.b == right.b;
                      });
  }
};

}  // namespace svp::vision
