// Owned by Wave 2 area C (entity primary crops).
#include "svp/vision/entity_crop_batch.hpp"

#include "svp/vision/entity_crop_cut.hpp"
#include "svp/vision/entity_crop_decode_groups.hpp"

#include <algorithm>
#include <atomic>
#include <future>
#include <optional>
#include <variant>

namespace svp::vision {
namespace {

// The frames one decode supplies to its jobs: a window replay's outputs at
// `ordinals`, or the one frame of a seek.
struct DecodedOutputs {
  std::vector<std::size_t> ordinals;
  std::vector<ColorRasterFrame> frames;
};

// The output a job takes; a seek has one.
std::size_t output_ordinal(const EntityCropJob& job) {
  const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode);
  return window != nullptr ? window->output_ordinal : 0;
}

// Runs the decode `group` (indices of `jobs`) shares, for the outputs its
// jobs take.
DecodedOutputs decode_for(std::span<const EntityCropJob> jobs, std::span<const std::size_t> group,
                          const EntityCropFrameSource& frames) {
  DecodedOutputs decoded;
  for (const std::size_t index : group) decoded.ordinals.push_back(output_ordinal(jobs[index]));
  std::sort(decoded.ordinals.begin(), decoded.ordinals.end());
  decoded.ordinals.erase(std::unique(decoded.ordinals.begin(), decoded.ordinals.end()),
                         decoded.ordinals.end());
  const EntityCropJob& job = jobs[group.front()];
  if (const auto* window = std::get_if<EntityCropWindowReplay>(&job.decode)) {
    decoded.frames = frames.decode_window(window->timestamps_us, decoded.ordinals,
                                          job.raster_width, job.raster_height);
  } else if (auto frame = frames.decode_seek(std::get<EntityCropSampleSeek>(job.decode).seek_us,
                                             job.raster_width, job.raster_height)) {
    decoded.frames.push_back(std::move(*frame));
  }
  return decoded;
}

std::optional<EntityCropPixels> crop_from(const DecodedOutputs& decoded,
                                          const EntityCropJob& job) {
  const auto found = std::lower_bound(decoded.ordinals.begin(), decoded.ordinals.end(),
                                      output_ordinal(job));
  const auto position = static_cast<std::size_t>(found - decoded.ordinals.begin());
  if (position >= decoded.frames.size()) return std::nullopt;
  return cut_entity_crop(decoded.frames[position], job);
}

}  // namespace

std::vector<std::size_t> run_entity_crop_batch(
    std::span<const EntityCropJob> jobs, const EntityCropFrameSource& frames,
    const EntityCropBatchExecution& execution,
    const std::function<void(std::size_t job_index, EntityCropPixels&& pixels)>& on_crop) {
  const auto groups = entity_crop_decode_groups(jobs);
  std::vector<char> cropped(jobs.size(), 0);
  std::atomic<std::size_t> next{0};
  const auto may_decode = [&] {
    return !execution.can_start_decode || execution.can_start_decode();
  };

  const auto run_groups = [&](bool additional_lane) {
    try {
      while (true) {
        if (additional_lane && execution.can_start_parallel_group &&
            !execution.can_start_parallel_group()) {
          return;
        }
        const std::size_t group_index = next.fetch_add(1);
        if (group_index >= groups.size()) return;
        if (!may_decode()) {
          next.store(groups.size());
          return;
        }
        const auto& group = groups[group_index];
        // One decode serves the group. Its frames are released before any
        // retry decodes again.
        std::vector<std::size_t> retry;
        {
          const DecodedOutputs shared = decode_for(jobs, group, frames);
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
          if (!may_decode()) {
            next.store(groups.size());
            return;
          }
          if (auto crop = crop_from(decode_for(jobs, {&index, 1}, frames), jobs[index])) {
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

}  // namespace svp::vision
