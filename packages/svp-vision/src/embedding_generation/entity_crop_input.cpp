// Owned by Wave 2 area C (entity primary crops): canonical entity primary crop inputs (RC2 §16.2.7).
#include "svp/vision/entity_crop_input.hpp"

#include "svp/models/thread_plan.hpp"
#include "svp/vision/canonical_frame_input.hpp"
#include "svp/vision/vision_embedding_input.hpp"
#include "svp/vision/visual_entity_frame_decoder.hpp"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <atomic>
#include <future>
#include <map>
#include <mutex>
#include <string>
#include <tuple>

#ifdef __APPLE__
#include <dispatch/dispatch.h>
#include <sys/sysctl.h>
#endif

namespace svp::vision {
namespace {

// Jobs decoded together: the same tracking window, or the same seek time, at
// the same raster.
using DecodeKey = std::tuple<int, std::int64_t, int, int>;
constexpr int kWindowReplayKey = 0;
constexpr int kSampleSeekKey = 1;

DecodeKey decode_key(const EntityCropJob& job) {
  if (const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
    return {kWindowReplayKey, static_cast<std::int64_t>(window->window_index), job.raster_width,
            job.raster_height};
  }
  return {kSampleSeekKey, std::get<EntityCropSampleSeek>(job.decode).seek_us, job.raster_width,
          job.raster_height};
}

// Groups in first-job order, each listing its jobs in job order.
std::vector<std::vector<std::size_t>> group_jobs(std::span<const EntityCropJob> jobs) {
  std::vector<std::vector<std::size_t>> groups;
  std::map<DecodeKey, std::size_t> group_of;
  for (std::size_t index = 0; index < jobs.size(); ++index) {
    const auto [entry, inserted] = group_of.try_emplace(decode_key(jobs[index]), groups.size());
    if (inserted) groups.emplace_back();
    groups[entry->second].push_back(index);
  }
  return groups;
}

// The decoded frames of one decode, by the job's output position: every
// output of a window replay, the one frame of a seek.
std::vector<ColorRasterFrame> decode_for(const EntityCropJob& job,
                                         const EntityCropFrameSource& frames) {
  if (const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
    return frames.decode_window(window->timestamps_us, job.raster_width, job.raster_height);
  }
  std::vector<ColorRasterFrame> decoded;
  if (auto frame = frames.decode_seek(std::get<EntityCropSampleSeek>(job.decode).seek_us,
                                      job.raster_width, job.raster_height)) {
    decoded.push_back(std::move(*frame));
  }
  return decoded;
}

std::optional<EntityCropPixels> crop_from(const std::vector<ColorRasterFrame>& decoded,
                                          const EntityCropJob& job) {
  std::size_t position = 0;
  if (const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
    position = window->output_ordinal;
  }
  if (position >= decoded.size()) return std::nullopt;
  return cut_entity_crop(decoded[position], job);
}

}  // namespace

EntityCropFrameSource ffmpeg_entity_crop_frame_source(
    const svp::media::MediaIngestPlan& media_plan, const std::filesystem::path& ffmpeg_path) {
  return {
      .decode_window =
          [&media_plan, ffmpeg_path](const std::vector<std::int64_t>& timestamps_us, int width,
                                     int height) {
            return decode_visual_entity_window(media_plan, ffmpeg_path, width, height,
                                               timestamps_us)
                .frames;
          },
      .decode_seek = [&media_plan, ffmpeg_path](std::int64_t seek_us, int width,
                                                int height) -> std::optional<ColorRasterFrame> {
        std::string error;
        std::vector<Srgb8Pixel> pixels = decode_rgb_frame_at(
            ffmpeg_path, media_plan.source_path, seek_us, width, height, error);
        if (pixels.empty()) return std::nullopt;
        return ColorRasterFrame{"", seek_us, width, height, true, std::move(pixels)};
      }};
}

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

std::vector<float> entity_crop_fit_model_input(const EntityCropPixels& crop) {
  constexpr int kSide = kVisionEmbeddingInputSide;
  const int longer = std::max(crop.width, crop.height);
  const int shorter = std::min(crop.width, crop.height);
  // RC2 §5.10 item 2: max(1, floor((short × side + floor(long / 2)) / long)).
  const int fitted_shorter = std::max(1, (shorter * kSide + longer / 2) / longer);
  const int width = crop.width >= crop.height ? kSide : fitted_shorter;
  const int height = crop.width >= crop.height ? fitted_shorter : kSide;

  const ColorRasterFrame frame{"", 0, crop.width, crop.height, true, crop.pixels};
  cv::Mat resized;
  cv::resize(srgb8_frame_to_cv_mat(frame), resized, cv::Size(width, height), 0.0, 0.0,
             cv::INTER_LINEAR);
  cv::Mat canvas(kSide, kSide, CV_8UC3,
                 cv::Scalar(kEntityCropFillRgb[0], kEntityCropFillRgb[1], kEntityCropFillRgb[2]));
  resized.copyTo(canvas(cv::Rect((kSide - width) / 2, (kSide - height) / 2, width, height)));
  return frame_to_clip_normalized_chw(canvas);
}

std::vector<std::size_t> run_entity_crop_batch(
    std::span<const EntityCropJob> jobs, const EntityCropFrameSource& frames,
    const EntityCropBatchExecution& execution,
    const std::function<void(std::size_t job_index, EntityCropPixels&& pixels)>& on_crop) {
  const auto groups = group_jobs(jobs);
  std::vector<char> cropped(jobs.size(), 0);
  std::atomic<std::size_t> next{0};

  const auto run_groups = [&](bool additional_lane) {
    try {
      while (true) {
        if (additional_lane && execution.can_start_parallel_group &&
            !execution.can_start_parallel_group()) {
          return;
        }
        const std::size_t group_index = next.fetch_add(1);
        if (group_index >= groups.size()) return;
        const auto& group = groups[group_index];
        // One decode serves the group. Its frames are released before any
        // retry decodes again.
        std::vector<std::size_t> retry;
        {
          const std::vector<ColorRasterFrame> shared = decode_for(jobs[group.front()], frames);
          for (const std::size_t index : group) {
            if (auto crop = crop_from(shared, jobs[index])) {
              cropped[index] = 1;
              on_crop(index, std::move(*crop));
            } else {
              retry.push_back(index);
            }
          }
        }
        // A frame the shared decode did not supply is decoded again for
        // that job alone, keeping its winning box.
        for (const std::size_t index : retry) {
          if (auto crop = crop_from(decode_for(jobs[index], frames), jobs[index])) {
            cropped[index] = 1;
            on_crop(index, std::move(*crop));
          }
        }
      }
    } catch (...) {
      next.store(groups.size());
      throw;
    }
  };

  const std::size_t lanes =
      std::clamp(execution.parallel_groups, std::size_t{1}, std::max<std::size_t>(1, groups.size()));
  std::vector<std::future<void>> workers;
  workers.reserve(lanes - 1);
  for (std::size_t lane = 1; lane < lanes; ++lane) {
    workers.push_back(std::async(std::launch::async, run_groups, true));
  }
  run_groups(false);
  for (auto& worker : workers) worker.get();

  std::vector<std::size_t> missing;
  for (std::size_t index = 0; index < jobs.size(); ++index) {
    if (cropped[index] == 0) missing.push_back(index);
  }
  return missing;
}

bool entity_crop_memory_allows_parallel_group() {
#ifdef __APPLE__
  int pressure = 0;
  std::size_t pressure_size = sizeof(pressure);
  return ::sysctlbyname("kern.memorystatus_vm_pressure_level", &pressure, &pressure_size,
                        nullptr, 0) != 0 ||
         pressure <= DISPATCH_MEMORYPRESSURE_NORMAL;
#else
  return true;
#endif
}

std::size_t local_entity_crop_lanes(int inference_intra_op_threads) {
  if (!entity_crop_memory_allows_parallel_group()) return 1;
  const auto host = svp::models::detect_host_cpu_topology();
  if (inference_intra_op_threads == svp::models::kRuntimeChoosesThreadCount) {
    inference_intra_op_threads = svp::models::onnx_runtime_default_pool_threads(host);
  }
  const std::int64_t helpers = std::max(0, inference_intra_op_threads - 1);
  return static_cast<std::size_t>(
      std::max<std::int64_t>(1, static_cast<std::int64_t>(host.logical_cpus) - helpers));
}

}  // namespace svp::vision
