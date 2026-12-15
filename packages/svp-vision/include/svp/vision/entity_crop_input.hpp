#pragma once

// Owned by Wave 2 area C (entity primary crops).
//
// Canonical entity primary crop inputs (RC2 §16.2.7 item 5, §5.10 item 2).
// A crop's pixels come from the decode transform that produced its evidence:
//   - a spatial region replays its owning tracking window
//     (decode_visual_entity_window over the window's timestamps) and takes
//     the window's output at the region's ordinal;
//   - a text region replays OCR's single-frame seek (decode_rgb_frame_at at
//     the requested sample time), at the canonical analysis raster its
//     bbox_px is in.
// Jobs that share one decode (one tracking window, or one seek time at one
// raster) are decoded once and cropped together; a job the shared decode
// cannot supply is retried alone with its own decode. Each crop is the
// half-open box of the decoded frame with no context pixels, then fitted
// into the model input by nomic_vision_v1_5_crop_fit_v1.

#include "svp/media/media_ingest_plan.hpp"
#include "svp/vision/color_frame_sampling.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace svp::vision {

// The reference model set's crop contract (spec/registries/
// reference-model-set.json), and its declared fill: the CLIP channel mean
// rounded to 8-bit sRGB, so filled pixels normalize to about zero.
inline constexpr std::string_view kEntityCropPreprocessingId = "nomic_vision_v1_5_crop_fit_v1";
inline constexpr std::array<std::uint8_t, 3> kEntityCropFillRgb{123, 117, 104};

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

// Where decoded frames come from. ffmpeg_entity_crop_frame_source decodes the
// source media; tests substitute their own.
struct EntityCropFrameSource {
  // The window's outputs in order; fewer than its timestamps when the decode
  // stopped early.
  std::function<std::vector<ColorRasterFrame>(const std::vector<std::int64_t>& timestamps_us,
                                              int width, int height)>
      decode_window;
  // nullopt when the seek yields no full frame.
  std::function<std::optional<ColorRasterFrame>(std::int64_t seek_us, int width, int height)>
      decode_seek;
};

[[nodiscard]] EntityCropFrameSource ffmpeg_entity_crop_frame_source(
    const svp::media::MediaIngestPlan& media_plan, const std::filesystem::path& ffmpeg_path);

struct EntityCropBatchExecution {
  // Decode groups run on up to this many lanes.
  std::size_t parallel_groups = 1;
  // Checked before an extra lane takes another group; false holds it back.
  std::function<bool()> can_start_parallel_group;
};

// Crops every job. `on_crop(job_index, pixels)` is called once per job that
// yields a crop, from any lane and in no particular order; the index is the
// job's position in `jobs`, so results are placed independently of lanes and
// retries. Returns the indices of jobs that yielded no crop, ascending.
[[nodiscard]] std::vector<std::size_t> run_entity_crop_batch(
    std::span<const EntityCropJob> jobs, const EntityCropFrameSource& frames,
    const EntityCropBatchExecution& execution,
    const std::function<void(std::size_t job_index, EntityCropPixels&& pixels)>& on_crop);

// The job's box of `frame`; nullopt when the frame is not the job's raster.
[[nodiscard]] std::optional<EntityCropPixels> cut_entity_crop(const ColorRasterFrame& frame,
                                                              const EntityCropJob& job);

// nomic_vision_v1_5_crop_fit_v1: bilinear resize so the longer side is the
// model input side with the aspect ratio kept, centered at the floor offset
// on a canvas of kEntityCropFillRgb, then CLIP-normalized CHW.
[[nodiscard]] std::vector<float> entity_crop_fit_model_input(const EntityCropPixels& crop);

// The lanes a local crop batch may use: one, unless memory pressure is
// normal, then the host's logical CPUs less the inference helper threads
// `inference_intra_op_threads` reserves.
[[nodiscard]] std::size_t local_entity_crop_lanes(int inference_intra_op_threads);

// False once the kernel reports memory pressure above normal.
[[nodiscard]] bool entity_crop_memory_allows_parallel_group();

}  // namespace svp::vision
